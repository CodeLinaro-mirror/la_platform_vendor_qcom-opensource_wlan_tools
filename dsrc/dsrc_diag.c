/*
 * Copyright (c) 2017, The Linux Foundation. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are
 * met:
 *     * Redistributions of source code must retain the above copyright
 *       notice, this list of conditions and the following disclaimer.
 *     * Redistributions in binary form must reproduce the above
 *       copyright notice, this list of conditions and the following
 *       disclaimer in the documentation and/or other materials provided
 *       with the distribution.
 *     * Neither the name of The Linux Foundation nor the names of its
 *       contributors may be used to endorse or promote products derived
 *       from this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED "AS IS" AND ANY EXPRESS OR IMPLIED
 * WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF
 * MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NON-INFRINGEMENT
 * ARE DISCLAIMED.  IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR
 * BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY,
 * WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE
 * OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN
 * IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <unistd.h>
#include <stdint.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <netpacket/packet.h>
#include <net/ethernet.h>
#include <linux/if_ether.h>
#include <linux/if.h>
#include <arpa/inet.h>
#include <errno.h>
#include <inttypes.h>
#include "dsrc_util.h"

#define WLAN_DEBUGFS_DIR_PATH "/sys/kernel/debug/wlan_wcnss"
#define WLAN_DEBUGFS_CHAN_STATS "dsrc_chan_stats"
#define WLAN_DEBUGFS_TX_STATS "dsrc_tx_stats"

#define INVALID_TX_POWER_VAL (255)

static unsigned long tx_stats_count = 0;

struct dsrc_tx_per_pkt_stats {
    uint32_t seq_no;
    uint32_t chan_freq;
    uint32_t bandwidth;
    uint8_t datarate;
    uint8_t tx_power;
    uint8_t mac_address[6];
};

struct dsrc_diag_opts {
    char *interface;
    char *tx_stats_cmd;
    char *channel_stats_cmd;
};

/*******************************************************************************
 * Usage message
 ******************************************************************************/
static
void dsrc_diag_usage(void)
{
    printf("Usage: dsrc_diag [-c | -t] [-i <interface>]\n");
    printf("Defaults: interface wlanocb0, print to stdout\n");
    printf("-i <interface> : interface name as found in listing by ifconfig\n");
    printf("-c <enable|disable|read>: dsrc channel statistics command.\n");
    printf("-t <enable|disable|read>: dsrc tx per packet statistics command.\n");
}

/*******************************************************************************
 * break the command arguments in to params.
 *
 * @param argc
 * @param argv
 * @param opts
 *
 * @return int 0 on success; -1 on error
 ******************************************************************************/
static
int dsrc_diag_getopts(int argc, char *argv[], struct dsrc_diag_opts *opts)
{
#define OPT_STRING "i:c:t:h?"
    int c;
    int rc = 0;

    /* defaults */
    opts->interface = "wlanocb0";

    if ((c = getopt(argc, argv, OPT_STRING)) != -1) {
         do {
            switch (c) {
            case 'i':
                opts->interface = optarg;
                break;
            case 'c':
                opts->channel_stats_cmd = optarg;
                break;
            case 't':
                opts->tx_stats_cmd = optarg;
                break;
            case '?':
            case 'h':
            default:
                rc = -1;
                dsrc_diag_usage();
                goto exit;
            }
        } while ((c = getopt(argc, argv, OPT_STRING)) != -1);
    } else {
        rc = -1;
        dsrc_diag_usage();
    }

exit:
    return rc;
}

static
void dsrc_diag_signal_handler(int sig_num)
{
    if(tx_stats_count) {
        printf("Got %lu per packet tx stats\n", tx_stats_count);
    }

    exit(sig_num);
}

static
int dsrc_diag_read_channel_stats(void)
{
    return 0;
}

static
int dsrc_diag_parse_channel_stats_cmd(const char *cmd)
{
    dsrc_diag_read_channel_stats();

    return 0;
}

static
int dsrc_diag_enable_tx_stats(int fd, int enable)
{
    int ret = 0;
    ssize_t n;

    if (enable) {
        n = write(fd, "1", 1);
    } else {
        n = write(fd, "0", 1);
    }
    if (n < 0) {
        printf("Error enable wlan tx_stats!\n");
        ret = -1;
    }

    return ret;
}

static
void print_per_pkt_tx_stats(struct dsrc_tx_per_pkt_stats *stats)
{
    printf("seq_no: %u\n", stats->seq_no);
    printf("channel freq: %u\n", stats->chan_freq);
    printf("data rate: MCS%u\n", stats->datarate);
    printf("tx power: ");
    if (INVALID_TX_POWER_VAL == stats->tx_power) {
        printf("invalid!\n");
    } else {
        printf("%u\n", stats->tx_power);
    }
    printf("channel width: %u\n", stats->bandwidth);
    printf("MAC address:");
    print_buffer(stats->mac_address, sizeof(stats->mac_address));
    printf("Got %lu per packet tx stats\n", tx_stats_count);
    printf ("\n");
}

static
int dsrc_diag_read_tx_stats(int fd)
{
    int ret = 0;
    ssize_t n = -1;
    struct dsrc_tx_per_pkt_stats stats = { 0 };

    do {
        n = read(fd, &stats, sizeof(stats));
        if (n < 0) {
            perror("Error read wlan tx_stats: ");
            ret = -1;
            goto exit;
        } else if (n == sizeof(stats)) {
            tx_stats_count++;
            print_per_pkt_tx_stats(&stats);
        }
    } while (n > 0);

exit:
    return ret;
}

static
int dsrc_diag_parse_tx_stats_cmd(const char *cmd)
{
    int ret = -1;
    int fd = -1;

    ret = chdir(WLAN_DEBUGFS_DIR_PATH);
    if (ret) {
        printf("Error change to wlan debugfs dir!\n");
        goto exit;
    }

    fd = open(WLAN_DEBUGFS_TX_STATS, O_RDWR);
    if (fd < 0) {
        printf("Error open wlan debugfs tx_stats!\n");
        goto exit;
    }

    if (!strcmp(cmd, "read")) {
        ret = dsrc_diag_read_tx_stats(fd);
    } else if (!strcmp(cmd, "enable")) {
        ret = dsrc_diag_enable_tx_stats(fd, 1);
    } else if (!strcmp(cmd, "disable")) {
        ret = dsrc_diag_enable_tx_stats(fd, 0);
    }

exit:
    if (fd >= 0) {
        close(fd);
    }
    return ret;
}

int main(int argc, char *argv[])
{
    int rc = 0;
    struct dsrc_diag_opts opts = { 0, };

    signal(SIGINT, dsrc_diag_signal_handler);

    rc = dsrc_diag_getopts(argc, argv, &opts);
    if (rc < 0) {
        goto exit;
    }

    if (opts.channel_stats_cmd) {
        dsrc_diag_parse_channel_stats_cmd(opts.channel_stats_cmd);
    }

    if (opts.tx_stats_cmd) {
        dsrc_diag_parse_tx_stats_cmd(opts.tx_stats_cmd);
    }

exit:
    return rc;
}
