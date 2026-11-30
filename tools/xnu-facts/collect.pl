#!/usr/bin/perl
# Machine facts, one per line, for tools/xnu-facts/report.py (runs on this Mac
# and in the guest, Apple's perl 5 on both):
#   F S <name>\t<value>        sysctl -a -e (one line per OID; values on one line)
#   F C <class>\t<count>       IORegistry classes (ioreg -l -w0)
#   F P <class>\t<key>\t<value> properties of each class's first instance
#   F N <path>\t<class>        IOService plane paths up to depth 4
use strict;
$| = 1;
open(my $s, '-|', 'sysctl -a -e 2>/dev/null') or die "sysctl: $!";
my ($name, $val);
while (my $l = <$s>) {
	chomp $l;
	if ($l =~ /^([a-z][\w.\-]*[\w])=(.*)$/) {
		print "F S $name\t$val\n" if defined $name;
		($name, $val) = ($1, $2);
	} elsif (defined $name) {
		$val .= ' ' . $l;   # a value that spans lines
	}
}
print "F S $name\t$val\n" if defined $name;
close $s;
# masked OIDs (CTLFLAG_MASKED: not in sysctl -a) that identify the machine
for my $n (qw(hw.model hw.product hw.target hw.machine kern.hv_support kern.osproductversion kern.osversion)) {
	my $v = `sysctl -n $n 2>/dev/null`;
	chomp $v;
	print "F S $n\t$v\n" if $? == 0;
}
open(my $r, '-|', 'ioreg -l -w0 2>/dev/null') or die "ioreg: $!";
my (%count, %seen, @stack, $cls);
while (my $l = <$r>) {
	chomp $l;
	if ($l =~ /^([ |]*)\+-o (.+?)  <class ([^,>]+)/) {
		my ($depth, $node) = (length($1) / 2, $2);
		$cls = $3;
		$#stack = $depth - 1 if @stack > $depth;
		$stack[$depth] = $node;
		print "F N " . join('/', @stack[0 .. $depth]) . "\t$cls\n" if $depth <= 4;
		$count{$cls}++;
		$cls = undef if $seen{$cls}++;   # properties of the first instance only
	} elsif (defined $cls && $l =~ /^[ |]*"([^"]+)" = (.*)$/) {
		my ($k, $v) = ($1, $2);
		$v = substr($v, 0, 200) . '...' if length($v) > 200;
		print "F P $cls\t$k\t$v\n";
	}
}
print "F C $_\t$count{$_}\n" for sort keys %count;
print "F END\n";
