#include <stdio.h>
#include "ntp-protocol.h"

static void print_bytes(const char *label, const void *field, size_t size)
{
    const unsigned char *bytes = field;
    printf("  %s:", label);
    for (size_t i = 0; i < size; ++i) {
        printf(" %02X", (unsigned int)bytes[i]);
    }
    putchar('\n');
}

static void show_timestamp(const char *stage, const ntp_timestamp_t *timestamp)
{
    puts(stage);
    print_bytes("seconds ", &timestamp->seconds, sizeof(timestamp->seconds));
    print_bytes("fraction", &timestamp->fraction, sizeof(timestamp->fraction));
}

int main(void)
{
    ntp_timestamp_t timestamp = {
        .seconds = 0x12345678,
        .fraction = 0x11223344
    };

    show_timestamp("Before conversion:", &timestamp);
    ntp_ts_to_net(&timestamp);
    show_timestamp("After ntp_ts_to_net():", &timestamp);
    ntp_ts_to_host(&timestamp);
    show_timestamp("After ntp_ts_to_host():", &timestamp);
    return 0;
}
