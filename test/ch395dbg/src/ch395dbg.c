/*
 * ch395dbg : low level debug tool for the CH395 (network chip)
 *
 * Every exchange is done directly on the two ports of the chip (no ch395-lib,
 * no kernel call) and is displayed in hexadecimal :
 *     > 41 01     command, then the data written
 *     < 00        data read
 *
 * The kernel does not know what is done here : reboot the Oric before using
 * the network normally.
 */

#include <stdio.h>
#include <conio.h>
#include <ctype.h>

#define CH395_DATA    (*(volatile unsigned char *)0x380)
#define CH395_COMMAND (*(volatile unsigned char *)0x381)

#define CMD_GET_IC_VER              0x01
#define CMD_RESET_ALL               0x05
#define CMD_CHECK_EXIST             0x06
#define CMD_SET_IP_ADDR             0x22
#define CMD_SET_GWIP_ADDR           0x23
#define CMD_SET_MASK_ADDR           0x24
#define CMD_GET_PHY_STATUS          0x26
#define CMD_INIT                    0x27
#define CMD_GET_GLOB_INT_STATUS     0x29
#define CMD_GET_CMD_STATUS          0x2C
#define CMD_GET_MAC_ADDR            0x40
#define CMD_DHCP_ENABLE             0x41
#define CMD_GET_DHCP_STATUS         0x42
#define CMD_GET_IP_INF              0x43
#define CMD_SET_FUN_PARA            0x55

#define STATUS_BUSY                 0x10
#define PHY_DISCONN                 0x01
#define GINT_DHCP                   0x08

#define LINE_SIZE                   36
#define KEY_ESC                     27

void wait_100ms(void);

static unsigned char in[20];
static unsigned char out[12];
static unsigned char line[LINE_SIZE + 1];

static unsigned char ip[4]   = { 192, 168, 1, 200 };
static unsigned char gw[4]   = { 192, 168, 1, 1 };
static unsigned char mask[4] = { 255, 255, 255, 0 };

/* ------------------------------------------------------------------ */
/* Access to the chip                                                  */
/* ------------------------------------------------------------------ */

/* Sends cmd and nout bytes of out[], reads nin bytes into in[] */
static void xfer(unsigned char cmd, unsigned char nout, unsigned char nin)
{
    unsigned char i;

    CH395_COMMAND = cmd;
    for (i = 0; i < nout; ++i)
        CH395_DATA = out[i];
    for (i = 0; i < nin; ++i)
        in[i] = CH395_DATA;
}

/* Same as xfer, then displays the exchange (after it : no effect on the timing) */
static void xfer_log(unsigned char cmd, unsigned char nout, unsigned char nin)
{
    unsigned char i;

    xfer(cmd, nout, nin);
    printf("> %02X", cmd);
    for (i = 0; i < nout; ++i)
        printf(" %02X", out[i]);
    printf("\n");
    for (i = 0; i < nin; ++i) {
        if ((i % 10) == 0)
            printf(i ? "\n<" : "<");
        printf(" %02X", in[i]);
    }
    if (nin)
        printf("\n");
}

static unsigned char read_byte(unsigned char cmd)
{
    xfer(cmd, 0, 1);
    return in[0];
}

static void wait_tenths(unsigned char n)
{
    while (n--)
        wait_100ms();
}

/* ------------------------------------------------------------------ */
/* Names of the values                                                 */
/* ------------------------------------------------------------------ */

static const char *phy_name(unsigned char v)
{
    switch (v) {
        case 0x01: return "disconnected";
        case 0x02: return "10M full";
        case 0x04: return "10M half";
        case 0x08: return "100M full";
        case 0x10: return "100M half";
    }
    return "UNKNOWN VALUE";
}

static const char *status_name(unsigned char v)
{
    switch (v) {
        case 0x00: return "success";
        case 0x10: return "busy";
        case 0x11: return "memory error";
        case 0x12: return "buffer error";
        case 0x13: return "timeout";
        case 0x14: return "route error";
        case 0x15: return "aborted";
        case 0x16: return "reset";
        case 0x17: return "closed";
        case 0x18: return "no connection";
        case 0x19: return "value error";
        case 0x1A: return "argument error";
        case 0x1B: return "already used";
        case 0x1C: return "MAC error";
        case 0x1D: return "connected";
    }
    return "UNKNOWN VALUE";
}

static void print_ints(unsigned char v)
{
    if (v & 0x01) printf(" UNREACH");
    if (v & 0x02) printf(" IPCONFLICT");
    if (v & 0x04) printf(" PHY");
    if (v & 0x08) printf(" DHCP");
    if (v & 0xF0) printf(" SOCKET");
    if (v == 0)   printf(" none");
    printf("\n");
}

static void print_ip(const char *name, unsigned char *p)
{
    printf("%s%u.%u.%u.%u\n", name, p[0], p[1], p[2], p[3]);
}

/* ------------------------------------------------------------------ */
/* One command each                                                    */
/* ------------------------------------------------------------------ */

/* Checks 4 values, 64 times each : finds bus errors */
static unsigned char check_exist(void)
{
    static const unsigned char values[4] = { 0x55, 0xAA, 0x00, 0xFF };
    unsigned char i, n, v, expected;
    unsigned int errors = 0;

    out[0] = 0x55;
    xfer_log(CMD_CHECK_EXIST, 1, 1);
    for (i = 0; i < 4; ++i) {
        out[0] = values[i];
        expected = ~values[i];
        for (n = 0; n < 64; ++n) {
            xfer(CMD_CHECK_EXIST, 1, 1);
            v = in[0];
            if (v != expected) {
                if (errors == 0)
                    printf("wrote %02X read %02X, not %02X\n", out[0], v, expected);
                ++errors;
            }
        }
    }
    printf("Check exist: %u error(s) / 256\n", errors);
    if (errors)
        return 0;
    return 1;
}

static void version(void)
{
    xfer_log(CMD_GET_IC_VER, 0, 1);
    printf("Version: %02X\n", in[0]);
}

static void reset_chip(void)
{
    xfer_log(CMD_RESET_ALL, 0, 0);
    wait_tenths(5);
    printf("Reset done (waited 0.5 s)\n");
}

/* Waits for the end of the last command. Displays each new status. */
static unsigned char wait_ready(void)
{
    unsigned char t, v, last;

    last = 0xEE;
    for (t = 0; t < 50; ++t) {
        v = read_byte(CMD_GET_CMD_STATUS);
        if (v != last) {
            printf("%u.%us cmd status %02X %s\n", t / 10, t % 10, v, status_name(v));
            last = v;
        }
        /* No "return v == 0" here : cc65 -O drops the compare with 0 */
        if (v == 0)
            return 1;
        if (v != STATUS_BUSY)
            return 0;
        wait_100ms();
    }
    printf("Still busy after 5 s\n");
    return 0;
}

static unsigned char init_chip(void)
{
    xfer_log(CMD_INIT, 0, 0);
    return wait_ready();
}

static void fun_para(void)
{
    /* Same value as the kernel : 4 bytes, socket close flag */
    out[0] = 0x08;
    out[1] = out[2] = out[3] = 0;
    xfer_log(CMD_SET_FUN_PARA, 4, 0);
}

static void cmd_status(void)
{
    xfer_log(CMD_GET_CMD_STATUS, 0, 1);
    printf("Cmd status: %s\n", status_name(in[0]));
}

static void phy(void)
{
    xfer_log(CMD_GET_PHY_STATUS, 0, 1);
    printf("Link: %s\n", phy_name(in[0]));
}

static void mac(void)
{
    unsigned char i, all_or, all_and;

    xfer_log(CMD_GET_MAC_ADDR, 0, 6);
    all_or = 0;
    all_and = 0xFF;
    for (i = 0; i < 6; ++i) {
        all_or |= in[i];
        all_and &= in[i];
    }
    if (all_or == 0 || all_and == 0xFF || (in[0] & 1))
        printf("MAC: INVALID ADDRESS\n");
    else
        printf("MAC: ok\n");
}

static void ip_inf(void)
{
    xfer_log(CMD_GET_IP_INF, 0, 20);
    print_ip("ip   ", in);
    print_ip("gw   ", in + 4);
    print_ip("mask ", in + 8);
    print_ip("dns1 ", in + 12);
    print_ip("dns2 ", in + 16);
}

static void dhcp(unsigned char mode)
{
    out[0] = mode;
    xfer_log(CMD_DHCP_ENABLE, 1, 0);
    wait_ready();
}

static void dhcp_status(void)
{
    xfer_log(CMD_GET_DHCP_STATUS, 0, 1);
    printf("DHCP: %s\n", in[0] == 0 ? "00 success" :
                         in[0] == 1 ? "01 error/no answer" : "UNKNOWN VALUE");
}

static void interrupts(void)
{
    xfer_log(CMD_GET_GLOB_INT_STATUS, 0, 1);
    printf("Int:");
    print_ints(in[0]);
    printf("(reading clears them)\n");
}

/* ------------------------------------------------------------------ */
/* Sequences                                                           */
/* ------------------------------------------------------------------ */

/* Displays the state of the chip each time it changes, during max seconds
   (0 : no limit). Any key stops it. Returns 1 if the chip has an ip. */
static unsigned char watch(unsigned char max)
{
    unsigned char s = 0, t = 0;
    unsigned char p, d, g, addr;
    unsigned char last_p = 0xEE, last_d = 0xEE, last_addr = 0;

    printf("Watching, a key to stop\n");
    for (;;) {
        g = read_byte(CMD_GET_GLOB_INT_STATUS);
        p = read_byte(CMD_GET_PHY_STATUS);
        d = read_byte(CMD_GET_DHCP_STATUS);
        xfer(CMD_GET_IP_INF, 0, 20);
        addr = in[0];

        if (p != last_p) {
            printf("%3us link %02X %s\n", s, p, phy_name(p));
            last_p = p;
        }
        if (g) {
            printf("%3us int %02X", s, g);
            print_ints(g);
        }
        if (d != last_d || (g & GINT_DHCP)) {
            printf("%3us dhcp status %02X\n", s, d);
            last_d = d;
        }
        if (addr != last_addr) {
            printf("%3us ", s);
            print_ip("ip ", in);
            last_addr = addr;
        }
        if (max && addr)
            return 1;
        if (kbhit()) {
            cgetc();
            printf("Stopped\n");
            if (addr)
                return 1;
            return 0;
        }
        wait_100ms();
        if (++t == 10) {
            t = 0;
            ++s;
            if (max && s >= max) {
                printf("%3us: no ip\n", s);
                return 0;
            }
        }
    }
}

static unsigned char wait_link(void)
{
    unsigned char t, v, last;

    last = 0xEE;
    for (t = 0; t < 100; ++t) {
        v = read_byte(CMD_GET_PHY_STATUS);
        if (v != last) {
            printf("%u.%us link %02X %s\n", t / 10, t % 10, v, phy_name(v));
            last = v;
        }
        if (v == 0x02 || v == 0x04 || v == 0x08 || v == 0x10)
            return 1;
        wait_100ms();
    }
    printf("No link after 10 s\n");
    return 0;
}

/* Reset, init and link, with a check of each step */
static unsigned char start_chip(unsigned char fixed_ip)
{
    unsigned char i;

    reset_chip();
    if (!check_exist()) {
        printf("STOP: the bus is not reliable\n");
        return 0;
    }
    version();
    if (fixed_ip) {
        /* Must be set before CMD_INIT */
        for (i = 0; i < 4; ++i) out[i] = ip[i];
        xfer_log(CMD_SET_IP_ADDR, 4, 0);
        for (i = 0; i < 4; ++i) out[i] = gw[i];
        xfer_log(CMD_SET_GWIP_ADDR, 4, 0);
        for (i = 0; i < 4; ++i) out[i] = mask[i];
        xfer_log(CMD_SET_MASK_ADDR, 4, 0);
        wait_100ms();
    }
    if (!init_chip()) {
        printf("STOP: init failed\n");
        return 0;
    }
    mac();
    if (!wait_link()) {
        printf("STOP: no link\n");
        return 0;
    }
    return 1;
}

static void full_dhcp(void)
{
    if (!start_chip(0))
        return;
    printf("Wait 2 s before the DHCP\n");
    wait_tenths(20);
    dhcp(1);
    if (watch(60))
        printf("DHCP OK\n");
    else
        printf("DHCP FAILED\n");
}

/* ------------------------------------------------------------------ */
/* Input                                                               */
/* ------------------------------------------------------------------ */

/* Returns the length, 0 if ESC */
static unsigned char read_line(void)
{
    unsigned char n = 0;
    unsigned char c;

    for (;;) {
        c = cgetc();
        if (c == 13) {
            printf("\n");
            line[n] = 0;
            return n;
        }
        if (c == KEY_ESC) {
            printf("\n");
            line[0] = 0;
            return 0;
        }
        if ((c == 127 || c == 8) && n) {
            --n;
            printf("\b \b");
        } else if (c >= ' ' && c < 127 && n < LINE_SIZE - 10) {
            line[n++] = c;
            putchar(c);
        }
    }
}

/* Reads an ip, keeps the current value if the line is empty */
static void ask_ip(const char *name, unsigned char *p)
{
    unsigned char value[4];
    unsigned char i, n;
    unsigned int v;
    unsigned char *s;

    for (;;) {
        printf("%s [%u.%u.%u.%u]\n: ", name, p[0], p[1], p[2], p[3]);
        if (read_line() == 0)
            return;
        s = line;
        for (i = 0; i < 4; ++i) {
            v = 0;
            for (n = 0; isdigit(*s) && n < 3; ++n)
                v = v * 10 + (*s++ - '0');
            if (n == 0 || v > 255 || *s != (i == 3 ? 0 : '.'))
                break;
            value[i] = v;
            ++s;
        }
        if (i == 4) {
            for (i = 0; i < 4; ++i)
                p[i] = value[i];
            return;
        }
        printf("Bad address\n");
    }
}

static void fixed_ip(void)
{
    printf("No DHCP. RETURN keeps the value.\n");
    ask_ip("ip", ip);
    ask_ip("gateway", gw);
    ask_ip("mask", mask);
    if (!start_chip(1))
        return;
    ip_inf();
    print_ip("Now, from a PC: ping ", ip);
}

/* ------------------------------------------------------------------ */
/* Ping, on the socket 0 in IP RAW mode                                */
/* ------------------------------------------------------------------ */

#define CMD_SET_IP_ADDR_SN          0x31
#define CMD_SET_PROTO_TYPE_SN       0x34
#define CMD_OPEN_SOCKET_SN          0x35
#define CMD_WRITE_SEND_BUF_SN       0x39
#define CMD_GET_RECV_LEN_SN         0x3B
#define CMD_READ_RECV_BUF_SN        0x3C
#define CMD_CLOSE_SOCKET_SN         0x3D
#define CMD_SET_IPRAW_PRO_SN        0x3E
#define CMD_GET_INT_STATUS_SN       0x30

#define PING_SIZE                   40

static unsigned char ping_ip[4] = { 192, 168, 1, 1 };
static unsigned char packet[PING_SIZE];

static void build_ping(unsigned char seq)
{
    unsigned char i;
    unsigned long sum = 0;

    for (i = 8; i < PING_SIZE; ++i)
        packet[i] = 'a' + (i - 8) % 26;
    packet[0] = 8;                  /* Echo request */
    packet[1] = packet[2] = packet[3] = 0;
    packet[4] = 0x4F;
    packet[5] = 0x52;
    packet[6] = 0;
    packet[7] = seq;
    for (i = 0; i < PING_SIZE; i += 2)
        sum += ((unsigned int)packet[i] << 8) | packet[i + 1];
    sum = (sum & 0xFFFF) + (sum >> 16);
    sum = ~(sum + (sum >> 16));
    packet[2] = (unsigned char)(sum >> 8);
    packet[3] = (unsigned char)sum;
}

/* Reads and displays the frame received on the socket 0 */
static void read_frame(unsigned int len)
{
    unsigned int n;
    unsigned char v;

    CH395_COMMAND = CMD_READ_RECV_BUF_SN;
    CH395_DATA = 0;
    CH395_DATA = (unsigned char)len;
    CH395_DATA = (unsigned char)(len >> 8);
    printf("received %u bytes", len);
    for (n = 0; n < len; ++n) {
        v = CH395_DATA;
        if (n < 40) {
            if ((n % 10) == 0)
                printf("\n<");
            printf(" %02X", v);
        }
    }
    printf("\n");
}

static void ping_test(void)
{
    unsigned char i, seq, v, last;
    unsigned int t, len;

    printf("The network must be started (A or F)\n");
    ask_ip("ping", ping_ip);

    out[0] = 0;
    xfer_log(CMD_CLOSE_SOCKET_SN, 1, 0);
    wait_100ms();
    out[1] = 0;                     /* IP RAW */
    xfer_log(CMD_SET_PROTO_TYPE_SN, 2, 0);
    for (i = 0; i < 4; ++i)
        out[i + 1] = ping_ip[i];
    xfer_log(CMD_SET_IP_ADDR_SN, 5, 0);
    out[1] = 1;                     /* ICMP */
    xfer_log(CMD_SET_IPRAW_PRO_SN, 2, 0);
    xfer_log(CMD_OPEN_SOCKET_SN, 1, 0);
    wait_100ms();
    if (!wait_ready())
        return;

    for (seq = 1; seq <= 2; ++seq) {
        build_ping(seq);
        printf("Request %u\n", seq);
        CH395_COMMAND = CMD_WRITE_SEND_BUF_SN;
        CH395_DATA = 0;
        CH395_DATA = PING_SIZE;
        CH395_DATA = 0;
        for (i = 0; i < PING_SIZE; ++i)
            CH395_DATA = packet[i];

        last = 0;
        for (t = 0; t < 30; ++t) {
            wait_100ms();
            out[0] = 0;
            xfer(CMD_GET_INT_STATUS_SN, 1, 1);
            v = in[0];
            if (v && v != last) {
                printf("%u.%us int %02X", t / 10, t % 10, v);
                if (v & 0x01) printf(" BUF_FREE");
                if (v & 0x02) printf(" SEND_OK");
                if (v & 0x04) printf(" RECV");
                if (v & 0x40) printf(" TIMEOUT");
                printf("\n");
            }
            last = v;
            xfer(CMD_GET_RECV_LEN_SN, 1, 2);
            len = in[0] | ((unsigned int)in[1] << 8);
            if (len) {
                read_frame(len);
                break;
            }
        }
        if (t == 30)
            printf("No answer after 3 s\n");
    }
    out[0] = 0;
    xfer(CMD_CLOSE_SOCKET_SN, 1, 0);
}

/* Reads hexadecimal bytes of line[] into raw[]. Returns the number, 0 if error */
static unsigned char raw[13];

static unsigned char parse_hex(void)
{
    unsigned char n = 0, c, v, digits;
    unsigned char *s = line;

    for (;;) {
        while (*s == ' ') ++s;
        if (*s == 0)
            return n;
        if (n == sizeof(raw))
            return 0;
        v = 0;
        for (digits = 0; digits < 2 && isxdigit(*s); ++digits) {
            c = toupper(*s++);
            v = (v << 4) | (c > '9' ? c - 'A' + 10 : c - '0');
        }
        if (digits == 0)
            return 0;
        raw[n++] = v;
    }
}

static void raw_command(void)
{
    unsigned char n, i, nin;
    unsigned char *s;

    printf("Command and data in hexa (ex: 41 01)\n: ");
    if (read_line() == 0)
        return;
    n = parse_hex();
    if (n == 0) {
        printf("Bad value\n");
        return;
    }
    for (i = 1; i < n; ++i)
        out[i - 1] = raw[i];

    printf("Number of bytes to read (0-20): ");
    read_line();
    nin = 0;
    for (s = line; isdigit(*s) && nin <= 20; ++s)
        nin = nin * 10 + (*s - '0');
    if (*s || nin > 20) {
        printf("Bad value\n");
        return;
    }
    xfer_log(raw[0], n - 1, nin);
}

/* ------------------------------------------------------------------ */

/* clrscr() of cc65 does not move the cursor used by printf : send a form feed */
static void cls(void)
{
    putchar(12);
}

static void menu(void)
{
    cls();
    printf("ch395dbg - CH395 low level debug\n\n");
    printf("A Full DHCP test, step by step\n");
    printf("F Fixed ip test (then ping it)\n");
    printf("W Watch link, interrupts, DHCP, ip\n");
    printf("P Ping, step by step\n\n");
    printf("1 Check exist        (06)\n");
    printf("2 Version            (01)\n");
    printf("3 Reset chip         (05)\n");
    printf("4 Set fun para 08    (55)\n");
    printf("5 Init + wait        (27)\n");
    printf("6 Command status     (2C)\n");
    printf("7 Link (PHY) status  (26)\n");
    printf("8 MAC address        (40)\n");
    printf("9 IP, gw, mask, dns  (43)\n");
    printf("D DHCP on            (41 01)\n");
    printf("O DHCP off           (41 00)\n");
    printf("S DHCP status        (42)\n");
    printf("I Interrupts         (29)\n");
    printf("R Raw command\n");
    printf("Q Quit\n\nChoice: ");
}

int main(void)
{
    unsigned char key;

    for (;;) {
        menu();
        key = toupper(cgetc());
        if (key == 'Q' || key == KEY_ESC) {
            printf("\nReboot before using the network\n");
            return 0;
        }
        cls();
        switch (key) {
            case 'A': full_dhcp();   break;
            case 'F': fixed_ip();    break;
            case 'W': watch(0);      break;
            case 'P': ping_test();   break;
            case '1': check_exist(); break;
            case '2': version();     break;
            case '3': reset_chip();  break;
            case '4': fun_para();    break;
            case '5': init_chip();   break;
            case '6': cmd_status();  break;
            case '7': phy();         break;
            case '8': mac();         break;
            case '9': ip_inf();      break;
            case 'D': dhcp(1);       break;
            case 'O': dhcp(0);       break;
            case 'S': dhcp_status(); break;
            case 'I': interrupts();  break;
            case 'R': raw_command(); break;
            default:  continue;
        }
        printf("\nPress a key");
        cgetc();
    }
}
