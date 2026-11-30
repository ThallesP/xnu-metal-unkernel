#!/usr/bin/perl
# Machine facts, one per line, for tools/xnu-facts/report.py (runs on this Mac
# and in the guest, Apple's perl 5 on both):
#   F S <name>\t<value>        sysctl -a -e (one line per OID; values on one line)
#   F C <class>\t<count>       IORegistry classes (ioreg -l -w0)
#   F P <class>\t<key>\t<value> properties of each class's first instance
#   F N <path>\t<class>        IOService plane paths up to depth 4
# Identifiers of the machine and its user never leave this script: serial
# numbers, UUIDs, ECID, MAC addresses, host and account names, radio identifiers
# and long binary values become <scrubbed-...>; keys, classes and counts stay.
# There is no option to keep them.
#   collect.pl --scrub < old.facts > clean.facts   the same for an older scan
# XNU_FACTS_KNOWN: more values to remove, one per line. Test: tests/facts/scrub.sh
use strict;
$| = 1;

# ---- scrubbing ----
# keys (sysctl names, IORegistry keys, keys inside a dictionary value) whose value identifies
my $ID_KEY = qr/serial|uuid|guid|udid|ecid|unique-?chip|chip-?unique|die-?id|\bmlb|mlb-|mac-?addr|macaddr|local-mac|hostname|computer-?name|nisdomain
	|owner|user-?name|account|apple-?id|imei|meid|iccid|\besn\b|b?ssid|b[dt][-_]?addr|bluetooth.*(addr|name|id\b)|(wifi|wlan|ieee80211).*(addr|name|id\b|country)
	|nonce|fingerprint|certificate|public-?key(?!-accel)|device-?(address|name)\b|battery-?id|root-snapshot|rollback-?id|chipid-?hash|manufacture-?date/xi;
my %KNOWN;
sub known { for (@_) { my $v = $_; $v =~ s/^\s+|\s+$//g;
	next if length $v < 5 || $v =~ /^(localhost|root|admin|guest|daemon|nobody|mobile|wheel|staff|users?|shared|macos|apple|0+|f+)$/i;
	$KNOWN{lc $v} = 1 } }
sub find_known {
	known(split /\n/, $ENV{XNU_FACTS_KNOWN} // '');
	known($ENV{USER} // '', $ENV{LOGNAME} // '', (getpwuid($<))[0] // '', (split /,/, (getpwuid($<))[6] // '')[0] // '');
	known(grep { !/^_/ } split /\n/, `ls /Users 2>/dev/null`);
	for my $c ('hostname', 'hostname -s', 'scutil --get ComputerName', 'scutil --get LocalHostName', 'scutil --get HostName') {
		my $v = `$c 2>/dev/null`; chomp $v; known($v);
		known($1) if $v =~ /^([^.]{5,})\./;
	}
	# the values under identifying keys of the whole registry, so that a copy under another key goes too
	for (split /\n/, `ioreg -l -w0 2>/dev/null`) {
		my ($k, $r) = /"([^"]+)" = (.*)$/ or next;
		next unless $k =~ /serial|uuid|udid|\bmlb|mlb-|mac-?addr/i;   # not names: a common word would be removed everywhere
		my ($v) = $r =~ /^<?"([^"]{8,64})"/ or next;
		known($v) if $v =~ /\d/;
	}
}
my $KNOWN_RE;
sub known_re {
	return $KNOWN_RE if defined $KNOWN_RE;
	my @k = sort { length $b <=> length $a } keys %KNOWN;
	# as text, and as the hex of its bytes (data properties)
	$KNOWN_RE = @k ? join('|', map { (quotemeta $_, unpack('H*', $_), unpack('H*', uc $_)) } @k) : '(?!)';
	return $KNOWN_RE = qr/$KNOWN_RE/i;
}
sub scrub_value {
	my ($v, $sysctl) = @_;   # a sysctl's numbers (CPU capabilities, addresses, clocks) are facts
	my $k = known_re();
	$v =~ s/$k/<scrubbed-known>/g;
	$v =~ s/\b[0-9A-F]{8}-[0-9A-F]{4}-[0-9A-F]{4}-[0-9A-F]{4}-[0-9A-F]{12}\b/<scrubbed-uuid>/gi;
	$v =~ s/\b[0-9A-F]{2}([:-])[0-9A-F]{2}(?:\1[0-9A-F]{2}){4,6}\b/<scrubbed-address>/gi;
	$v =~ s/[\w.+-]+\@[\w-]+\.[\w.-]+/<scrubbed-mail>/g;
	$v =~ s{/Users/(?!Shared\b)[^/\s"<>]+}{/Users/<scrubbed-user>}g;
	$v =~ s/<[0-9a-f]{12,}(\.\.\.)?>?/<scrubbed-data>/gi;                  # data of 6 bytes (an address) and more
	$v =~ s/\b(?=[A-Z0-9]*\d)(?=[A-Z0-9]*[A-Z])[A-Z0-9]{10,}\b/<scrubbed-serial>/g;   # serial-like tokens
	$v =~ s/\b\d{12,}\b/<scrubbed-number>/g unless $sysctl;                               # ECID-sized numbers
	# a dictionary inside the value
	$v =~ s/"([^"]*)"\s*=\s*(?:"[^"]*"?|<[^>]*>?|\([^()]*\)?|[^,}"<(]+)/my ($m, $n) = ($&, $1); $n =~ $ID_KEY ? "\"$n\"=<scrubbed-key>" : $m/ge;
	$v =~ s/[\w:+\/=-]{3,}\.\.\.$/<cut>.../;                               # an older scan's cut value
	return $v;
}
sub scrub_fact {   # one output line
	my ($l) = @_;
	return $l unless $l =~ /^F ([SPNC]) (.*)$/s;
	my ($t, @f) = ($1, split /\t/, $2, -1);
	if ($t eq 'S') { my $n = shift @f; my $v = join "\t", @f; 
		# a small number or nothing under such a name is a setting or a count
		return "F S $n\t" . ($n =~ $ID_KEY && $v !~ /^\s*(\d{1,11}|\(none\))?\s*$/ ? '<scrubbed-key>' : scrub_value($v, 1)) }
	if ($t eq 'P') { my ($c, $k) = (shift @f, shift(@f) // ''); my $v = join "\t", @f; return "F P $c\t" . scrub_value($k) . "\t" . ($k =~ $ID_KEY ? '<scrubbed-key>' : scrub_value($v)) }
	if ($t eq 'N') { my $c = pop @f; return "F N " . scrub_value(join "\t", @f) . "\t$c" }
	return $l;
}
sub emit { print scrub_fact($_[0]), "\n" }
find_known();
if (@ARGV && $ARGV[0] eq '--scrub') {
	while (my $l = <STDIN>) { chomp $l; print scrub_fact($l), "\n" }
	exit 0;
}
# ---- end scrubbing ----

open(my $s, '-|', 'sysctl -a -e 2>/dev/null') or die "sysctl: $!";
my ($name, $val);
while (my $l = <$s>) {
	chomp $l;
	if ($l =~ /^([a-z][\w.\-]*[\w])=(.*)$/) {
		emit("F S $name\t$val") if defined $name;
		($name, $val) = ($1, $2);
	} elsif (defined $name) {
		$val .= ' ' . $l;   # a value that spans lines
	}
}
emit("F S $name\t$val") if defined $name;
close $s;
# masked OIDs (CTLFLAG_MASKED: not in sysctl -a) that identify the machine
for my $n (qw(hw.model hw.product hw.target hw.machine kern.hv_support kern.osproductversion kern.osversion)) {
	my $v = `sysctl -n $n 2>/dev/null`;
	chomp $v;
	emit("F S $n\t$v") if $? == 0;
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
		emit("F N " . join('/', @stack[0 .. $depth]) . "\t$cls") if $depth <= 4;
		$count{$cls}++;
		$cls = undef if $seen{$cls}++;   # properties of the first instance only
	} elsif (defined $cls && $l =~ /^[ |]*"([^"]+)" = (.*)$/) {
		my ($k, $v) = ($1, $2);
		my $line = scrub_fact("F P $cls\t$k\t$v");   # before cutting: a cut identifier would not match
		$line = substr($line, 0, 200 + length("F P $cls\t$k\t")) . '...' if length($line) > 200 + length("F P $cls\t$k\t");
		print "$line\n";
	}
}
print "F C $_\t$count{$_}\n" for sort keys %count;
print "F END\n";
