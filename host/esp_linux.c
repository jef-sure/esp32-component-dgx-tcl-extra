/* What the command esp info asks of the chip and the linux target of ESP-IDF does not answer. */
#include <ifaddrs.h>
#include <linux/if_packet.h>
#include <net/if.h>
#include <stdio.h>
#include <string.h>

#include "esp_err.h"
#include "esp_flash.h"
#include "esp_mac.h"
#include "esp_private/esp_clk.h"
#include "esp_private/partition_linux.h"

/* Weak: a version of ESP-IDF that has them for the linux target goes first. */

/* The address of the first network interface of the computer; without one, an address of the kind anybody may take. */
__attribute__((weak)) esp_err_t esp_efuse_mac_get_default(uint8_t *mac)
{
    static const uint8_t own[6] = {2};
    memcpy(mac, own, sizeof own);
    struct ifaddrs *interfaces;
    if (getifaddrs(&interfaces) != 0) return ESP_OK;
    for (const struct ifaddrs *one = interfaces; one; one = one->ifa_next) {
        if (!one->ifa_addr || one->ifa_addr->sa_family != AF_PACKET || one->ifa_flags & IFF_LOOPBACK) continue;
        const struct sockaddr_ll *link = (const struct sockaddr_ll *)one->ifa_addr;
        if (link->sll_halen != sizeof own || !memcmp(link->sll_addr, "\0\0\0\0\0\0", sizeof own)) continue;
        memcpy(mac, link->sll_addr, sizeof own);
        break;
    }
    freeifaddrs(interfaces);
    return ESP_OK;
}

/* The file ESP-IDF keeps the partitions in. */
__attribute__((weak)) esp_err_t esp_flash_get_size(esp_flash_t *chip, uint32_t *size)
{
    const size_t file = esp_partition_get_file_mmap_ctrl_act()->flash_file_size;
    *size = file ? file : ESP_PARTITION_DEFAULT_EMULATED_FLASH_SIZE;
    return ESP_OK;
}

__attribute__((weak)) int64_t esp_clk_cpu_freq(void)
{
    static const struct {const char *path, *format; double unit;} sources[] = {
        {"/sys/devices/system/cpu/cpu0/cpufreq/cpuinfo_max_freq", "%lf", 1e3},
        {"/proc/cpuinfo", "cpu MHz : %lf", 1e6},
    };
    for (unsigned i = 0; i < sizeof sources / sizeof *sources; ++i) {
        FILE *file = fopen(sources[i].path, "r");
        if (!file) continue;
        char line[256];
        double value = 0;
        while (fgets(line, sizeof line, file) && sscanf(line, sources[i].format, &value) != 1) {
        }
        fclose(file);
        if (value > 0) return (int64_t)(value * sources[i].unit);
    }
    return 0;
}
