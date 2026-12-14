FLAGS="-g -O0 -Wall -Wextra -fsanitize=address"
SRC="src/secstack.c src/canary_utils.c src/dump_funcs.c"

gcc $FLAGS "$1" $SRC
