#!/bin/bash
# tools/xnu-facts/collect.pl keeps no identifier of the machine: every value below is made up.
# Checks that none of them survives --scrub, that keys, classes and counts do, that a second
# pass changes nothing, that live collection goes through the same code, and that report.py
# still reads the result.
set -euo pipefail
R=$(cd "$(dirname "$0")/../.." && pwd); C=$R/tools/xnu-facts/collect.pl; T=$(mktemp -d "${TMPDIR:-/tmp}/scrub.XXXXXX"); trap 'rm -rf "$T"' EXIT
t() { printf '%b\n' "$1"; }
{
t 'F S hw.model\tMadeUpMac9,9'
t 'F S hw.memsize\t17179869184'
t 'F S kern.hostname\tzebrahost.example'
t 'F S kern.bootsessionuuid\t0A1B2C3D-1111-2222-3333-444455556666'
t 'F S kern.osversion\t99Z99'
t 'F S hw.optional.arm.caps\t918273645918273645'
t 'F S hw.serialdebugmode\t0'
t 'F S kern.nisdomainname\t'
t 'F S user.home\t/Users/quaggauser/Library'
t 'F C IOMedia\t3'
t 'F N Root/Dev/quaggauser headphones/leaf\tIOFake'
t 'F N Root/Media/0A1B2C3D-1111-2222-3333-444455556666/x\tIOMedia'
t 'F P IOPlatformExpertDevice\tIOPlatformSerialNumber\t"FAKESER0001"'
t 'F P IOPlatformExpertDevice\tIOPlatformUUID\t"0A1B2C3D-1111-2222-3333-444455556666"'
t 'F P IOPlatformExpertDevice\tmodel\t<"MadeUpMac9,9">'
t 'F P Plat\tunique-chip-id\t1234567890123456'
t 'F P Plat\tcopied-elsewhere\t1234567890123456'
t 'F P Plat\tmlb-serial-number\t<"FAKEMLB00000000001">'
t 'F P Panel\traw-panel-serial-number\t"FAKEPANEL00X1+PROD+Y1"'
t 'F P Panel\tcalibration\t"prefix FAKEPANEL00X1 suffix"'
t 'F P Panel\tblob\t<46414b4550414e454c3030583100aabbccddeeff0011>'
t 'F P Batt\tBatteryData\t{"Serial"="FAKEBATT77","CycleCount"=12,"ManufactureDate"=998877}'
t 'F P Batt\tCycleCount\t12'
t 'F P Disk\tDevice Characteristics\t{"Serial Number"="FAKEDISK55","Product Name"="MADEUP SSD","Capacity"=5}'
t 'F P Net\tIOMACAddress\t<02aabbccddee>'
t 'F P Bt\tBD_ADDR\t<02aabbccdd01>'
t 'F P Bt\tBTAddress\t<02aabbccdd02>'
t 'F P Bt\tunnamed\t<02aabbccdd03>'
t 'F P Bt\tsix\t<02aabbccdd>'
t 'F P Net\tnote\t"link 02:aa:bb:cc:dd:ee up"'
t 'F P Net\tSSID\t"quaggawifi"'
t 'F P Bt\tBluetoothDeviceAddress\t"02-aa-bb-cc-dd-ee"'
t 'F P Part\tlabel\t"unit ZZTOKEN12345 ok"'
t 'F P Part\tpath\t"/Users/okapiuser/Library"'
t 'F P Mail\tcontact\t"quagga.user@example.org"'
t 'F P Cut\tlong\t{"Serial Number"="FAKECUTVAL...'
t 'F P Cut\ttail\t"value fakecut-part...'
t 'F END'
} > "$T/in"
export XNU_FACTS_KNOWN=$'quaggauser\nzebrahost\nFAKEPANEL00X1\nFAKESER0001'
perl "$C" --scrub < "$T/in" > "$T/out"
fail=0; no() { if grep -q -i -F -- "$1" "$T/out"; then echo "FAIL: $1 survived"; fail=1; fi; }
for v in zebrahost quagga 0A1B2C3D 444455556666 FAKESER0001 1234567890123456 FAKEMLB FAKEPANEL 46414b4550414e454c FAKEBATT FAKEDISK 998877 02aabbccddee 02aabbccdd01 02aabbccdd02 02aabbccdd03 02:aa:bb 02-aa-bb example.org ZZTOKEN okapiuser FAKECUTVAL fakecut-part; do no "$v"; done
has() { if ! grep -q -F -- "$(t "$1")" "$T/out"; then echo "FAIL: lost: $1"; fail=1; fi; }
has 'F S hw.model\tMadeUpMac9,9'; has 'F S hw.memsize\t17179869184'; has 'F S kern.osversion\t99Z99'; has 'F C IOMedia\t3'
has 'F P IOPlatformExpertDevice\tmodel\t<"MadeUpMac9,9">'; has 'F S hw.optional.arm.caps\t918273645918273645'; has 'F S hw.serialdebugmode\t0'; grep -q "$(printf '^F S kern.nisdomainname\t$')" "$T/out" || { echo 'FAIL: empty value'; fail=1; }; has 'F P Batt\tCycleCount\t12'; has '"CycleCount"=12'; has 'F P IOPlatformExpertDevice\tIOPlatformSerialNumber\t<scrubbed-key>'; has '"Capacity"=5'
cut -f1 "$T/in" | sed 's/quaggauser.*//; s/0A1B.*//' > "$T/k1"; cut -f1 "$T/out" | sed 's/<scrubbed.*//' > "$T/k2"; cmp -s "$T/k1" "$T/k2" || { echo "FAIL: keys changed"; fail=1; }
[ "$(wc -l < "$T/in")" = "$(wc -l < "$T/out")" ] || { echo "FAIL: line count"; fail=1; }
perl "$C" --scrub < "$T/out" > "$T/out2"; cmp -s "$T/out" "$T/out2" || { echo "FAIL: a second pass changes it"; diff "$T/out" "$T/out2" | head -4; fail=1; }
python3 "$R/tools/xnu-facts/report.py" "$T/out" "$T/out" > "$T/report" && grep -q '^facts: this Mac' "$T/report" || { echo "FAIL: report.py"; fail=1; }
# live collection: made-up sysctl and ioreg first in PATH, long values cut only after scrubbing
mkdir -p "$T/bin"
printf '#!/bin/bash\n[ "$1" = -a ] && { echo "kern.hostname=zebrahost"; echo "hw.model=MadeUpMac9,9"; } || exit 1\n' > "$T/bin/sysctl"
printf '#!/bin/bash\necho "+-o Root  <class IORegistryEntry, id 0x1>"\necho "  | \\"pad\\" = \\"%s FAKEPANEL00X1 end\\""\necho "  | \\"IOPlatformSerialNumber\\" = \\"FAKELIVE001\\""\necho "  | \\"other\\" = \\"copy fakelive001 here\\""\n' "$(printf 'x%.0s' $(seq 1 188))" > "$T/bin/ioreg"
chmod +x "$T/bin/"*; PATH="$T/bin:$PATH" perl "$C" > "$T/out"
for v in zebrahost FAKEPANEL FAKELIVE; do no "$v"; done; has 'F S hw.model\tMadeUpMac9,9'; has 'F P IORegistryEntry\tpad'; has 'F END'
if [ $fail = 0 ]; then echo "facts scrub: pass"; else exit 1; fi
