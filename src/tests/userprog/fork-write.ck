# -*- perl -*-
use strict;
use warnings;
use tests::tests;
check_expected ([<<'EOF']);
(fork-write) begin
(fork-write) create "test.txt"
(fork-write) open "test.txt"
(fork-write) end
fork-write: exit(0)
(fork-write) end
fork-write: exit(0)
(fork-write) abcdefghijklmnopqrstu
(fork-write) open "test.txt"
(fork-write) abcdefghijklmnopqrstu
(fork-write) end
fork-write: exit(0)
EOF
pass;