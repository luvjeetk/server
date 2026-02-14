# ------------------------------------------------------------------------------
#                              Test Summary
# ------------------------------------------------------------------------------
# This test checks whether the MySQL core dump file is expected to be TRIMMED
# or NOT TRIMMED based on how memory is mapped by the mariadbd process.
#
# What this script does:
# 1. It retrieves MySQL runtime values:
#      - pid_file (location of mariadbd PID)
#      - innodb_buffer_pool_size
#      - innodb_log_buffer_size
#
# 2. Using the PID file, it finds the running mysqld process ID.
#
# 3. It reads /proc/<pid>/smaps to inspect the memory regions allocated
#    by the mysqld process.
#
# 4. From the smaps output, it identifies candidate memory regions that:
#      - are smaller than 2GB
#      - contain the "dd" VmFlag (indicating the region is eligible for
#        core dump trimming)
#
# 5. It sums the size of these candidate memory regions.
#
# 6. It compares this total against the required memory size:
#      required = buffer_pool_size + (2 * innodb_log_buffer_size)
#
# 7. If the candidate memory is large enough to cover the required memory,
#    the script concludes that the core dump will be TRIMMED. Otherwise,
#    it reports NOT TRIMMED.
#
# Purpose:
# This helps verify whether large InnoDB memory regions (buffer pool and
# log buffer) will be excluded from the core dump, preventing unnecessarily
# large core files.
#
# There are commented print lines which can be used to debug in case of failure.
# ------------------------------------------------------------------------------


# Get the full path name of the PID file
--let $pid_file= query_get_value(SELECT @@pid_file, @@pid_file, 1)
--let PIDFILE= $pid_file

# Get innodb_buffer_pool_size
--let $innodb_buffer_pool_size= query_get_value(SELECT @@innodb_buffer_pool_size, @@innodb_buffer_pool_size, 1)
--let BUFFER_POOL_SIZE= $innodb_buffer_pool_size

# Get innodb_log_buffer_size
--let $innodb_log_buffer_size= query_get_value(SELECT @@innodb_log_buffer_size, @@innodb_log_buffer_size, 1)
--let LOG_BUFFER_SIZE= $innodb_log_buffer_size

perl;

use strict;
use warnings;

my $pid_file = $ENV{'PIDFILE'} or die "PIDFILE not set";

# Buffer pool size
my $buffer_pool_size = $ENV{'BUFFER_POOL_SIZE'};

# Total log buffer size (buf + flush_buf)
my $total_log_buffer_size = $ENV{'LOG_BUFFER_SIZE'} * 2;

# Convert to KB
my $buffer_pool_kb = int($buffer_pool_size / 1024);
my $total_log_buffer_kb = int($total_log_buffer_size / 1024);

print "# Buffer pool size $buffer_pool_kb kB\n";
print "# Total log buffer size $total_log_buffer_kb kB\n";

# Ignore regions larger than 2GB
my $max_region_kb = 2 * 1024 * 1024;

# Sum of candidate regions
my $candidate_sum_kb = 0;

# Get PID of mysqld
open(my $fh, '<', $pid_file) || die "Cannot open pid file $pid_file\n";
my $pid = <$fh>;
$pid =~ s/\s//g;
close($fh);

if ($pid eq "") {
  die "Couldn't retrieve PID from PID file.\n";
}

print "# Perl: mysqld PID = $pid\n";

# Open smaps
my $smaps_file = "/proc/$pid/smaps";

open(my $sm, '<', $smaps_file) or die "Cannot open $smaps_file\n";

my $current_size_kb = 0;

while (my $line = <$sm>) {

  if ($line =~ /^Size:\s+(\d+)\s+kB/) {
    $current_size_kb = $1;
  }

  if ($line =~ /^VmFlags:\s+(.*)/) {
    my $flags = $1;

    # Candidate region conditions
    if ($current_size_kb <= $max_region_kb &&
        $flags =~ /\bdd\b/) {

        print "# Candidate region with dd flag: $current_size_kb kB\n";
        $candidate_sum_kb += $current_size_kb;
    }
  }
}

close($sm);

print "# Total candidate memory with dd flag: $candidate_sum_kb kB\n";

my $required_kb = $buffer_pool_kb + $total_log_buffer_kb;

print "# Required memory to trim: $required_kb kB\n";

print "-------------------------------\n";
if ($candidate_sum_kb >= $required_kb) {
  print "Core file = TRIMMED\n";
}
else {
  print "Core file = NOT TRIMMED\n";
}
print "-------------------------------\n";

EOF
