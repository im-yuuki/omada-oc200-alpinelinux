#!/bin/sh
# Check the packed board description, independent of the kernel config.
set -eu
spi=/soc/bus@d0000000/spi@10600
status=$(fdtget -t s "$2" "$spi" status)
case $1 in
    firmware)
        children=$(fdtget -l "$2" "$spi")
        [ "$status" = disabled ] && [ -z "$children" ] && exit 0 ;;
    recovery)
        chip=$(fdtget -t s "$2" "$spi/spi-flash@0" compatible)
        [ "$status" = okay ] && [ "$chip" = jedec,spi-nor ] && exit 0 ;;
esac
echo "Unexpected SPI0 configuration in $1 DTB: $2" >&2
exit 1
