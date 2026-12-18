#!/bin/sh
# gbatime DS / 3DS build: the GBA build places code and data in its memories
# by section name (.iwram*, .ewram*, *_scratch overlays, see app/gbatime.ld).
# The DS and 3DS have one big RAM: such sections are renamed to ones their
# linker scripts place (.text.*, .data.*, .bss.*), keeping their flags.
# Usage: sections.sh OBJCOPY OBJDUMP file.o
OC=$1; OD=$2; F=$3
ARGS=$("$OD" -h "$F" | awk '
/^ *[0-9]+ /{name=$2; getline; flags=$0;
 if(name ~ /^\.(iwram|ewram|sbss)/ || name ~ /_scratch$/){
  n++; if(flags ~ /CODE/) t=".text.port" n; else if(flags ~ /CONTENTS/) t=".data.port" n; else t=".bss.port" n;
  printf "--rename-section %s=%s ", name, t }}')
[ -z "$ARGS" ] || "$OC" $ARGS "$F"
