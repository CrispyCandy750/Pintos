# -*- perl -*-
use strict;
use warnings;
use tests::tests;
check_expected ([<<'EOF']);
(fork-write-2) begin
(fork-write-2) create "test.txt"
(fork-write-2) open "test.txt"
(fork-write-2) end
fork-write-2: exit(0)
(fork-write-2) ijklmno
(fork-write-2) end
fork-write-2: exit(0)
(fork-write-2) abhijklmpqrstu
(fork-write-2) end
fork-write-2: exit(0)
EOF
pass;