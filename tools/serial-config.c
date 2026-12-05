/*
 * serial-sync.c
 *
 * Portable Unix / macOS serial prompt responder.
 *
 * Usage:
 *   serial-sync [-time] [-wifi] [-ssid <ssid>] [-secret <secret>]
 *               [-timeout <seconds>] <serial-port>
 *
 * Serial port settings:
 *   115200 baud, 8N1, no software flow control, no hardware flow control.
 *
 * Behavior:
 *   -time   Wait for the substring "Sync time", then send time(0) + "\n".
 *   -wifi   Wait for the substring "WiFi", then send SSID and secret,
 *           each terminated by "\n".
 *   -timeout
 *           Optional. 0 means wait forever.
 */

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <sys/types.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#ifndef O_CLOEXEC
#define O_CLOEXEC 0
#endif

#ifndef IXANY
#define IXANY 0
#endif

#ifndef IEXTEN
#define IEXTEN 0
#endif

#ifndef OLCUC
#define OLCUC 0
#endif

#define DEFAULT_BAUD B115200
#define DEFAULT_TIMEOUT_SEC 0 /* 0 = wait forever */

/*
 * Parity selection.
 *
 * The requirement says "8 bit, 1 parity".  In serial terminology a parity
 * setting is normally none / even / odd, not a count.  This code defaults
 * to 8N1.  If your firmware really wants a parity bit, change this to:
 *
 *   #define DEFAULT_PARITY PAR_EVEN
 * or
 *   #define DEFAULT_PARITY PAR_ODD
 */
enum parity { PAR_NONE, PAR_EVEN, PAR_ODD };

#define DEFAULT_PARITY PAR_NONE
#define OUT_BUF_SIZE 64

static void usage(const char *prog) {
  fprintf(
      stderr,
      "usage: %s [-time] [-wifi] [-ssid <ssid>] [-secret <secret>] "
      "[-timeout <sec>] <serial-port>\n"
      "  -time           wait for \"Sync time\" and send time(0) + newline\n"
      "  -wifi           wait for \"WiFi\" and send SSID and secret\n"
      "  -ssid <s>       SSID, required with -wifi\n"
      "  -secret <s>     secret, required with -wifi\n"
      "  -timeout <sec>  0 = no timeout, default = 0 = wait forever\n",
      prog);
}

static void die_msg(const char *msg) {
  fprintf(stderr, "%s\n", msg);
  exit(1);
}

/*
 * Search for a byte-string in a buffer.
 *
 * This does not assume the buffer is NUL-terminated, so it also works if
 * the serial stream contains embedded NUL bytes.
 */
static const char *find_from(const char *hay, size_t hay_len, size_t start,
                             const char *needle, size_t needle_len) {
  if (start > hay_len)
    return NULL;

  if (needle_len == 0)
    return hay;

  if (hay_len < needle_len)
    return NULL;

  size_t limit = hay_len - needle_len;

  for (size_t i = start; i <= limit; ++i) {
    if (memcmp(hay + i, needle, needle_len) == 0)
      return hay + i;
  }

  return NULL;
}

static void set_serial_termios(struct termios *t) {
  /*
   * Raw mode, no local processing, no line buffering, no software
   * XON/XOFF flow control, no hardware RTS/CTS flow control.
   */
  t->c_iflag &= ~(IGNBRK | BRKINT | PARMRK | ISTRIP | INLCR | IGNCR | ICRNL |
                  IGNPAR | IXON | IXOFF | IXANY);

  t->c_oflag &=
      ~(OPOST | ONLCR | OCRNL | ONOCR | ONLRET | OFDEL | OXTABS | OLCUC);

  t->c_lflag &= ~(ICANON | ECHO | ECHOE | ECHOK | ECHONL | ISIG | IEXTEN);

  /*
   * 8 data bits.
   * 1 stop bit => CSTOPB cleared.
   * No parity by default.
   */
  t->c_cflag &= ~(CSIZE | PARENB | PARODD | CSTOPB | CRTSCTS);
  t->c_cflag |= CS8 | CLOCAL | CREAD;

  if (DEFAULT_PARITY == PAR_EVEN)
    t->c_cflag |= PARENB;
  else if (DEFAULT_PARITY == PAR_ODD)
    t->c_cflag |= PARENB | PARODD;

  cfsetispeed(t, DEFAULT_BAUD);
  cfsetospeed(t, DEFAULT_BAUD);

  t->c_cc[VMIN] = 1;
  t->c_cc[VTIME] = 0;
}

static int write_all(int fd, const char *s, size_t len) {
  size_t off = 0;

  while (off < len) {
    ssize_t n = write(fd, s + off, len - off);

    if (n < 0) {
      if (errno == EINTR)
        continue;

      perror("write");
      return -1;
    }

    if (n == 0) {
      perror("write: zero bytes written");
      return -1;
    }

    off += (size_t)n;
  }

  while (tcdrain(fd) != 0) {
    if (errno != EINTR) {
      perror("tcdrain");
      return -1;
    }
  }

  return 0;
}

static long long elapsed_ms(const struct timeval *start,
                            const struct timeval *now) {
  long long ms = (long long)(now->tv_sec - start->tv_sec) * 1000LL +
                 (long long)(now->tv_usec - start->tv_usec) / 1000LL;

  if (ms < 0)
    ms = 0;

  return ms;
}

int main(int argc, char **argv) {
  int do_time = 0;
  int do_wifi = 0;
  int timeout_sec = DEFAULT_TIMEOUT_SEC;

  const char *ssid = NULL;
  const char *secret = NULL;
  const char *port = NULL;

  for (int i = 1; i < argc; ++i) {
    if (strcmp(argv[i], "-time") == 0) {
      do_time = 1;
    } else if (strcmp(argv[i], "-wifi") == 0) {
      do_wifi = 1;
    } else if (strcmp(argv[i], "-ssid") == 0) {
      if (++i >= argc) {
        usage(argv[0]);
        die_msg("-ssid requires a value");
      }
      ssid = argv[i];
    } else if (strcmp(argv[i], "-secret") == 0) {
      if (++i >= argc) {
        usage(argv[0]);
        die_msg("-secret requires a value");
      }
      secret = argv[i];
    } else if (strcmp(argv[i], "-timeout") == 0) {
      char *end = NULL;
      long v;

      if (++i >= argc) {
        usage(argv[0]);
        die_msg("-timeout requires a value");
      }

      v = strtol(argv[i], &end, 10);

      if (end == argv[i] || *end != '\0' || v < 0 || v > 1000000) {
        usage(argv[0]);
        die_msg("bad -timeout value");
      }

      timeout_sec = (int)v;
    } else if (argv[i][0] == '-' && argv[i][1] != '\0') {
      fprintf(stderr, "unknown option: %s\n", argv[i]);
      usage(argv[0]);
      return 1;
    } else {
      if (port != NULL) {
        fprintf(stderr, "only one serial port may be specified\n");
        usage(argv[0]);
        return 1;
      }
      port = argv[i];
    }
    if (do_wifi) {
      if (strlen(ssid) + strlen(secret) + 1 > OUT_BUF_SIZE) {
        fprintf(stderr, "For long SSID and/or SECRET use Web interface\n");
        return 1;
      }
    }
  }

  if (port == NULL) {
    usage(argv[0]);
    return 1;
  }

  if (do_wifi && (ssid == NULL || secret == NULL)) {
    fprintf(stderr, "-wifi requires both -ssid and -secret\n");
    usage(argv[0]);
    return 1;
  }

  /*
   * Open non-blocking first so that a port without carrier does not hang
   * the open() call before we have a chance to set CLOCAL.
   */
  int fd = open(port, O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
  if (fd < 0) {
    fprintf(stderr, "open %s: %s\n", port, strerror(errno));
    return 1;
  }

  struct termios orig;
  struct termios tty;

  if (tcgetattr(fd, &orig) != 0) {
    fprintf(stderr, "tcgetattr %s: %s\n", port, strerror(errno));
    close(fd);
    return 1;
  }

  tty = orig;
  set_serial_termios(&tty);

  if (tcsetattr(fd, TCSANOW, &tty) != 0) {
    fprintf(stderr, "tcsetattr %s: %s\n", port, strerror(errno));
    close(fd);
    return 1;
  }

  /* Now switch to blocking I/O.  We will use poll() for timeouts. */
  int fl = fcntl(fd, F_GETFL, 0);
  if (fl < 0) {
    perror("fcntl F_GETFL");
    close(fd);
    return 1;
  }

  fl &= ~O_NONBLOCK;

  if (fcntl(fd, F_SETFL, fl) != 0) {
    perror("fcntl F_SETFL");
    close(fd);
    return 1;
  }

  /* Discard anything that might have arrived before we configured the port. */
  (void)tcflush(fd, TCIOFLUSH);

  int got_time = do_time ? 0 : 1;
  int got_wifi = do_wifi ? 0 : 1;
  int done = (got_time != 0) && (got_wifi != 0);

  int rc = 0;
  struct timeval start_time;

  if (timeout_sec > 0)
    gettimeofday(&start_time, NULL);

  enum { RBUF_SIZE = 512, BUF_SIZE = 4096 };

  char rbuf[RBUF_SIZE];
  char buf[BUF_SIZE];
  size_t buf_len = 0;

  while (!done) {
    struct pollfd pfd = {fd, POLLIN, 0};
    int poll_timeout = -1; /* -1 = block forever */

    if (timeout_sec > 0) {
      struct timeval now;
      gettimeofday(&now, NULL);

      long long elapsed = elapsed_ms(&start_time, &now);
      long long remaining = (long long)timeout_sec * 1000LL - elapsed;

      if (remaining <= 0) {
        fprintf(stderr, "timeout waiting for prompt\n");
        rc = 1;
        break;
      }

      if (remaining > 1000000000LL)
        poll_timeout = 1000000000;
      else
        poll_timeout = (int)remaining;
    }

    int pr = poll(&pfd, 1, poll_timeout);

    if (pr < 0) {
      if (errno == EINTR)
        continue;

      perror("poll");
      rc = 1;
      break;
    }

    if (pr == 0) {
      fprintf(stderr, "timeout waiting for prompt\n");
      rc = 1;
      break;
    }

    if (!(pfd.revents & (POLLIN | POLLERR | POLLHUP | POLLNVAL)))
      continue;

    ssize_t n = read(fd, rbuf, sizeof(rbuf));

    if (n == 0) {
      if (!done)
        rc = 1;
      break;
    }

    if (n < 0) {
      if (errno == EINTR || errno == EAGAIN)
        continue;

      if (errno == EIO) {
        if (!done)
          rc = 1;
        break;
      }

      perror("read");
      rc = 1;
      break;
    }

    /*
     * Append to our search buffer.
     *
     * The buffer always keeps room for a final NUL.  If it would overflow,
     * discard oldest bytes.
     */
    size_t add = (size_t)n;

    if (add > sizeof(buf) - 1)
      add = sizeof(buf) - 1;

    if (buf_len + add >= sizeof(buf)) {
      size_t max = sizeof(buf) - 1;

      if (add > max) {
        buf_len = 0;
        add = max;
      } else {
        size_t keep = max - add;

        if (keep > buf_len)
          keep = buf_len;

        if (keep < buf_len)
          memmove(buf, buf + buf_len - keep, keep);

        buf_len = keep;
      }
    }

    memcpy(buf + buf_len, rbuf, add);
    buf_len += add;
    buf[buf_len] = '\0';

    size_t pos = 0;
    size_t discard_at = 0;
    int matched = 0;

    /*
     * Process any required prompts found in the buffer.
     *
     * If both -time and -wifi were requested, this handles prompts in
     * the order they appear.
     */
    while (pos < buf_len && rc == 0) {
      size_t best_pos = (size_t)-1;
      size_t best_len = 0;
      int best_kind = 0; /* 1 = time, 2 = wifi */

      if (do_time && !got_time) {
        const char *p =
            find_from(buf, buf_len, pos, "Sync time", sizeof "Sync time" - 1);

        if (p) {
          best_pos = (size_t)(p - buf);
          best_len = sizeof "Sync time" - 1;
          best_kind = 1;
        }
      }

      if (do_wifi && !got_wifi) {
        const char *p = find_from(buf, buf_len, pos, "WiFi", sizeof "WiFi" - 1);

        if (p) {
          size_t q = (size_t)(p - buf);

          if (best_pos == (size_t)-1 || q < best_pos) {
            best_pos = q;
            best_len = sizeof "WiFi" - 1;
            best_kind = 2;
          }
        }
      }

      if (best_pos == (size_t)-1)
        break;

      matched = 1;

      if (best_kind == 1) {
        char out[OUT_BUF_SIZE];
        time_t now = time(0);

        int len = snprintf(out, sizeof(out), "%lld\n", (long long)now);

        if (len < 0 || (size_t)len >= sizeof(out)) {
          rc = 1;
          break;
        }

        if (write_all(fd, out, (size_t)len) != 0) {
          rc = 1;
          break;
        }

        got_time = 1;
        discard_at = best_pos + best_len;
        pos = discard_at;
        (void)tcflush(fd, TCIOFLUSH);
      } else {
        /*
         * Current WiFi reply format:
         *
         *   SSID\n
         *   secret\n
         *
         * Change this if your firmware expects a different layout,
         * for example one line:  "ssid secret\n"
         */
        char out[OUT_BUF_SIZE];
        int max_len = strlen(ssid) + strlen(secret) + 3;
        if (max_len > sizeof(out)) {
          fprintf(stderr, "Too large SSID and/or SECRET\n");
          exit(1);
        }

        int len = sprintf(out, "%s\n%s\n", ssid, secret);

        if (write_all(fd, out, (size_t)len) != 0) {
          rc = 1;
          break;
        }

        got_wifi = 1;
        discard_at = best_pos + best_len;
        pos = discard_at;
        (void)tcflush(fd, TCIOFLUSH);
      }
    }

    if (rc != 0)
      break;

    if (matched && discard_at > 0) {
      if (discard_at > buf_len)
        discard_at = buf_len;

      memmove(buf, buf + discard_at, buf_len - discard_at);
      buf_len -= discard_at;
      buf[buf_len] = '\0';
    }

    if ((!do_time || got_time) && (!do_wifi || got_wifi))
      done = 1;
  }

  /*
   * Disconnect:
   *   flush output, restore original port settings, close.
   */
  (void)tcflush(fd, TCIOFLUSH);
  (void)tcsetattr(fd, TCSANOW, &orig);
  close(fd);

  return rc;
}
