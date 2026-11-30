#!/usr/bin/env python3
"""
IOHIDFamily's event-definition headers for macOS 26's wire format.

Apple generates IOHIDEventTypes.h, IOHIDEventFieldDefs.h, IOHIDEventStructDefs.h
and IOHIDEventMacroDefs.h from a definition file that is not published; the last
published copies are IOHIDFamily-1915.140.3's. This script edits those copies to
the layout this Mac's IOKit.framework uses, as measured by
tests/darwin/probes/hideventlayout.c (the user-space side) and checked by
tools/xnu-hid/layoutmodel.c (the same experiment on these headers): the two
outputs must agree (tools/xnu-hid/check-layout.sh).

  defs-macos26.py SRC_DIR DST_DIR

What changed since 1915 (each item from the probe's output):
  - Collection (37) gained usagePage, usage (u16 each) and ungroupForLegacy.
  - Digitizer (11): field 23 (Roll) shares twist's storage (angle.twist / angle.roll).
  - GameController (35): the extended part is l4, r4, bottom.m1..m4 (fields
    19..24); l5/r5 are gone.
  - Translation (4), Pointer (17) and Digitizer (11): the positions, pressures, angles and
    orientation are doubles (macOS's kernel-to-user format, read with
    IOHIDEventCreateWithBytesInternal, which the IOHIDEventServicePlugin uses;
    IOHIDEventCreateData's bytes are another format, with fixed point and a
    size field that says so). What this script took for reserved tails (+12, +16, +56) was the widening.
  - New types: 41 ForceStage, 42 TouchSensitiveButton, 43 HeartRate (rate,
    confidence (double), location, generationCount); 40 has no name. Only
    HeartRate is created by the kernel and gets a layout.
"""
import os
import re
import sys

SRC, DST = sys.argv[1], sys.argv[2]
files = {n: open(os.path.join(SRC, n)).read() for n in
         ('IOHIDEventTypes.h', 'IOHIDEventFieldDefs.h', 'IOHIDEventStructDefs.h', 'IOHIDEventMacroDefs.h')}


def sub1(name, old, new):
    s = files[name]
    if s.count(old) != 1:
        sys.exit(f'defs-macos26: {name}: expected one match of {old[:60]!r}, found {s.count(old)}')
    files[name] = s.replace(old, new)


# ---- types ----
sub1('IOHIDEventTypes.h', '    kIOHIDEventTypeGenericGesture,\n    kIOHIDEventTypeCount, // This should always be last',
     '    kIOHIDEventTypeGenericGesture,\n'
     '    kIOHIDEventTypeUnnamed40,               // 40: exists in macOS 26 (no name, not created by the kernel)\n'
     '    kIOHIDEventTypeForceStage,\n'
     '    kIOHIDEventTypeTouchSensitiveButton,\n'
     '    kIOHIDEventTypeHeartRate,               // 43\n'
     '    kIOHIDEventTypeCount, // This should always be last')
sub1('IOHIDEventTypes.h', '    kIOHIDDigitizerEventEstimatedPressure                   = 1<<30,',
     '    kIOHIDDigitizerEventEstimatedPressure                   = 1<<30,\n'
     '    kIOHIDDigitizerEventEstimatedRoll                       = 1u<<31,   /* macOS 26: next of the series (unverified) */')
_t = files['IOHIDEventTypes.h']
_i = _t.rindex('#endif')
files['IOHIDEventTypes.h'] = _t[:_i] + '''
/* macOS 26 (tools/xnu-hid/defs-macos26.py) */
typedef enum {
    kIOHIDHeartRateSensorLocationUnknown = 0,
    kIOHIDHeartRateSensorLocationWatch,
    kIOHIDHeartRateSensorLocationLeftHeadphone,
    kIOHIDHeartRateSensorLocationRightHeadphone,
} IOHIDHeartRateSensorLocation;   /* order unverified */

''' + _t[_i:]

# ---- field numbers ----
fd = files['IOHIDEventFieldDefs.h'].rstrip()
extra_fields = '''
/* macOS 26 (tools/xnu-hid/defs-macos26.py) */
static const IOHIDEventField kIOHIDEventFieldCollectionUsagePage                               =  (IOHIDEventFieldBase(kIOHIDEventTypeCollection) | 0);
static const IOHIDEventField kIOHIDEventFieldCollectionUsage                                   =  (IOHIDEventFieldBase(kIOHIDEventTypeCollection) | 1);
static const IOHIDEventField kIOHIDEventFieldCollectionUngroupForLegacy                        =  (IOHIDEventFieldBase(kIOHIDEventTypeCollection) | 2);
static const IOHIDEventField kIOHIDEventFieldDigitizerRoll                                     =  (IOHIDEventFieldBase(kIOHIDEventTypeDigitizer) | 23);
static const IOHIDEventField kIOHIDEventFieldGameControllerButtonM1                            =  (IOHIDEventFieldBase(kIOHIDEventTypeGameController) | 21);
static const IOHIDEventField kIOHIDEventFieldGameControllerButtonM2                            =  (IOHIDEventFieldBase(kIOHIDEventTypeGameController) | 22);
static const IOHIDEventField kIOHIDEventFieldGameControllerButtonM3                            =  (IOHIDEventFieldBase(kIOHIDEventTypeGameController) | 23);
static const IOHIDEventField kIOHIDEventFieldGameControllerButtonM4                            =  (IOHIDEventFieldBase(kIOHIDEventTypeGameController) | 24);
static const IOHIDEventField kIOHIDEventFieldHeartRateRate                                     =  (IOHIDEventFieldBase(kIOHIDEventTypeHeartRate) | 0);
static const IOHIDEventField kIOHIDEventFieldHeartRateConfidence                               =  (IOHIDEventFieldBase(kIOHIDEventTypeHeartRate) | 1);
static const IOHIDEventField kIOHIDEventFieldHeartRateLocation                                 =  (IOHIDEventFieldBase(kIOHIDEventTypeHeartRate) | 2);
static const IOHIDEventField kIOHIDEventFieldHeartRateGenerationCount                          =  (IOHIDEventFieldBase(kIOHIDEventTypeHeartRate) | 3);
#define kIOHIDDigitizerEventUpdateRollMask (1u << IOHIDEventFieldOffsetOf(kIOHIDEventFieldDigitizerRoll))
'''
m = list(re.finditer(r'#endif', fd))
files['IOHIDEventFieldDefs.h'] = fd[:m[-1].start()] + extra_fields + fd[m[-1].start():] + '\n'
# L5/R5 left the extended controller (M1/M2 took fields 21/22)
for old in ('ButtonL5', 'ButtonR5'):
    files['IOHIDEventFieldDefs.h'] = re.sub(r'static const IOHIDEventField kIOHIDEventFieldGameController%s[^\n]*\n' % old, '',
                                            files['IOHIDEventFieldDefs.h'])

# ---- structs ----
S = 'IOHIDEventStructDefs.h'
sub1(S, '''    uint8_t depth;
    uint8_t reserved[3];
} IOHIDCollectionEventData;''', '''    uint8_t depth;
    uint8_t reserved[3];
    uint16_t usagePage;
    uint16_t usage;
    uint8_t ungroupForLegacy;
    uint8_t reserved2[3];
} IOHIDCollectionEventData;''')
sub1(S, '''    IOHIDGameControllerEventData base;
    uint32_t thumbstickButtonLeft:1;
    uint32_t thumbstickButtonRight:1;
    IOFixed l4;
    IOFixed l5;
    IOFixed r4;
    IOFixed r5;
} __IOHIDGameControllerEventData;''', '''    IOHIDGameControllerEventData base;
    uint32_t thumbstickButtonLeft:1;
    uint32_t thumbstickButtonRight:1;
    IOFixed l4;
    IOFixed r4;
    struct {
        IOFixed m1;
        IOFixed m2;
        IOFixed m3;
        IOFixed m4;
    } bottom;
} __IOHIDGameControllerEventData;''')
sub1(S, '''    IOFixed auxPressure;
    IOFixed twist;
    uint32_t orientationType;''', '''    IOFixed auxPressure;
    union {
        IOFixed twist;
        IOFixed roll;
    } angle;
    uint32_t orientationType;''')
st = files[S].rstrip()
m = list(re.finditer(r'#endif', st))
files[S] = st[:m[-1].start()] + '''typedef struct {
    uint32_t size;
    IOHIDEventType type;
    uint32_t options;
    uint8_t depth;
    uint8_t reserved[3];
    uint32_t rate;
    IOHIDDouble confidence;
    uint32_t location;
    uint32_t generationCount;
} IOHIDHeartRateEventData;

typedef struct {
    IOHIDHeartRateEventData base;
} __IOHIDHeartRateEventData;

''' + st[m[-1].start():] + '\n'

# ---- field macros ----
M = 'IOHIDEventMacroDefs.h'
mac = files[M]
mac = mac.replace('->twist)', '->angle.twist)').replace('->twist =', '->angle.twist =')
mac = mac.replace('kIOHIDEventFieldGameControllerButtonL5', 'kIOHIDEventFieldGameControllerButtonM1')
mac = mac.replace('kIOHIDEventFieldGameControllerButtonR5', 'kIOHIDEventFieldGameControllerButtonM2')
mac = mac.replace('->l5)', '->bottom.m1)').replace('->l5 =', '->bottom.m1 =')
mac = mac.replace('->r5)', '->bottom.m2)').replace('->r5 =', '->bottom.m2 =')
files[M] = mac

AS = ('Integer', 'Double', 'Fixed')
CK = {'Integer': 'INTEGER', 'Double': 'DOUBLE', 'Fixed': 'FIXED'}


def cases(field, cast, member, kind, setget, asx):
    p = f'(({cast}*)event)->{member}'
    if setget == 'Set':
        body = f'            {p} = (typeof({p})) CAST_{CK[asx]}_TO_{kind}(value); \\\n'
    else:
        body = f'            value = (typeof(value))CAST_{kind}_TO_{CK[asx]}({p}); \\\n'
    return f'        case {field}: \\\n{body}            break; \\\n'


def add_fields(tname, fields):
    """fields: (const, cast type, member, kind) into the type's Set/Get x Integer/Double/Fixed blocks"""
    for sg in ('Set', 'Get'):
        for asx in AS:
            hook = f'        _IOHID{tname}{sg}SynthesizedFieldsAs{asx}Macro(event,field) \\\n'
            new = ''.join(cases(f, c, mbr, k, sg, asx) for f, c, mbr, k in fields)
            sub1(M, hook, new + hook)


add_fields('Collection', [('kIOHIDEventFieldCollectionUsagePage', 'IOHIDCollectionEventData', 'usagePage', 'INTEGER'),
                          ('kIOHIDEventFieldCollectionUsage', 'IOHIDCollectionEventData', 'usage', 'INTEGER'),
                          ('kIOHIDEventFieldCollectionUngroupForLegacy', 'IOHIDCollectionEventData', 'ungroupForLegacy', 'INTEGER')])
add_fields('Digitizer', [('kIOHIDEventFieldDigitizerRoll', 'IOHIDDigitizerEventData', 'angle.roll', 'FIXED')])
add_fields('GameController', [('kIOHIDEventFieldGameControllerButtonM3', '__IOHIDGameControllerEventData', 'bottom.m3', 'FIXED'),
                              ('kIOHIDEventFieldGameControllerButtonM4', '__IOHIDGameControllerEventData', 'bottom.m4', 'FIXED')])

# HeartRate: a new type, its blocks modelled on Collection's
hr = [('kIOHIDEventFieldHeartRateRate', 'IOHIDHeartRateEventData', 'rate', 'INTEGER'),
      ('kIOHIDEventFieldHeartRateConfidence', 'IOHIDHeartRateEventData', 'confidence', 'DOUBLE'),
      ('kIOHIDEventFieldHeartRateLocation', 'IOHIDHeartRateEventData', 'location', 'INTEGER'),
      ('kIOHIDEventFieldHeartRateGenerationCount', 'IOHIDHeartRateEventData', 'generationCount', 'INTEGER')]
blocks = ''
for asx in AS:
    for sg in ('Set', 'Get'):
        body = ''.join(cases(f, c, mbr, k, sg, asx) for f, c, mbr, k in hr)
        blocks += (f'#define _IOHIDHeartRate{sg}FieldsAs{asx}Macro(event, field) \\\ncase kIOHIDEventTypeHeartRate:\\\n{{\\\n'
                   f'    switch (field)\\\n    {{\\\n{body}        _IOHIDHeartRate{sg}SynthesizedFieldsAs{asx}Macro(event,field) \\\n'
                   f'    }}\\\n    break;\\\n}}\\\n\n')
blocks += '#define _IOHIDHeartRateSetFieldsAsDataMacro(event, field) \\\n\n#define _IOHIDHeartRateGetFieldsAsDataMacro(event, field) \\\n\n'
for asx in AS + ('Data',):
    for sg in ('Get', 'Set'):
        blocks += f'#ifndef _IOHIDHeartRate{sg}SynthesizedFieldsAs{asx}Macro\n#define _IOHIDHeartRate{sg}SynthesizedFieldsAs{asx}Macro(event, field)\n#endif\n'
sub1(M, '#define _IOHIDGameControllerSetFieldsAsIntegerMacro(event, field) \\\n',
     blocks + '#define _IOHIDGameControllerSetFieldsAsIntegerMacro(event, field) \\\n')
for sg in ('Set', 'Get'):
    for asx in AS + ('Data',):
        # aggregator lists: "     _IOHIDCollectionSetFieldsAsIntegerMacro(event, field)\" (Set) / "    _IOHID...(event, field) \" (Get)
        rx = re.compile(r'^( +)_IOHIDCollection%sFieldsAs%sMacro\(event, field\)( ?)\\\n' % (sg, asx), re.M)
        mm = rx.findall(files[M])
        if len(mm) != 1:
            sys.exit(f'defs-macos26: aggregator for {sg}/{asx}: {len(mm)} matches')
        files[M] = rx.sub(lambda m: m.group(0) + f'{m.group(1)}_IOHIDHeartRate{sg}FieldsAs{asx}Macro(event, field){m.group(2)}\\\n', files[M])
for which, sz in (('IOHIDEventGetBaseSize', 'IOHIDHeartRateEventData'), ('IOHIDEventGetSize', '__IOHIDHeartRateEventData')):
    i = files[M].index(f'#define {which}(type, size')
    j = files[M].index('      default:\\\n', i)
    files[M] = files[M][:j] + f'      case kIOHIDEventTypeHeartRate:\\\n          size = sizeof ({sz});\\\n          break; \\\n' + files[M][j:]

# ---- the kernel-to-user format: doubles where IOHIDEvent.cpp writes CAST_FIXED_TO_DOUBLE ----
WIDE = ('IOHIDTranslationEventData', 'IOHIDPointerEventData', 'IOHIDDigitizerEventData')
for n in WIDE:
    m = re.search(r'typedef struct \{(?:(?!typedef struct).)*?\} ' + n + ';', files[S], re.S)
    if not m or 'IOFixed' not in m[0]:
        sys.exit(f'defs-macos26: no fixed fields found in {n}')
    files[S] = files[S].replace(m[0], m[0].replace('IOFixed', 'IOHIDDouble'), 1)
out = []
for ln in files[M].split('\n'):
    if any('((' + n + '*)event)->' in ln for n in WIDE) and 'CAST_' in ln:
        if 'value = (typeof(value))' in ln:      # a getter: the member is a double now
            ln = (ln.replace('CAST_FIXED_TO_INTEGER(', 'CAST_DOUBLE_TO_INTEGER(').replace('CAST_FIXED_TO_DOUBLE(', 'CAST_DOUBLE_TO_DOUBLE(')
                  .replace('CAST_FIXED_TO_FIXED(', 'CAST_DOUBLE_TO_FIXED('))
        else:                                     # a setter: the value, as a double
            ln = (ln.replace('CAST_INTEGER_TO_FIXED(value)', 'CAST_INTEGER_TO_DOUBLE(value)').replace('CAST_SHORTINTEGER_TO_FIXED(value)', 'CAST_INTEGER_TO_DOUBLE(value)')
                  .replace('CAST_DOUBLE_TO_FIXED(value)', 'CAST_DOUBLE_TO_DOUBLE(value)').replace('CAST_FIXED_TO_FIXED(value)', 'CAST_FIXED_TO_DOUBLE(value)'))
    out.append(ln)
files[M] = '\n'.join(out)

os.makedirs(DST, exist_ok=True)
for n, s in files.items():
    open(os.path.join(DST, n), 'w').write(s)
print('defs-macos26: wrote', ', '.join(files))
