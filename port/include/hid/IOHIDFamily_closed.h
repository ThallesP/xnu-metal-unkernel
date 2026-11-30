/*
 * IOHIDFamily built into the kernel: identifiers its open-source drop
 * (IOHIDFamily-2238.120.5) uses but does not define. They come from Apple's
 * private headers: AppleHIDUsageTables.h is an empty stub upstream, and some
 * private keys and option bits are newer than any published header.
 *
 * Evidence for each value, in order of preference:
 *   [kc]    the string is in this Mac's arm64 kernelcache (IOHIDFamily's
 *           strings: IM4P payload, lzfse, strings; done by hand, name matches only,
 *           not traced to the code that uses them)
 *   [known] recalled from public sources (Karabiner-Elements' tables); not looked
 *           up or checked against a binary when written
 *   [name]  derived from the identifier; not found in the binaries. These only
 *           feed paths for Apple hardware or features absent from this
 *           machine (time sync, fast path, TCC-gated devices, accessories).
 * The event layouts are not here: tools/xnu-hid/defs-macos26.py, checked by
 * tools/xnu-hid/check-layout.sh against this Mac's IOKit.framework.
 */
#pragma once
#ifdef __cplusplus
#include <stdint.h>
#endif

/* ---- private registry / option keys ---- */
#define kIOHIDDKStartKey                         "HIDDKStart"                        /* [kc] */
#define kIOHIDDeviceForceInterfaceRematchKey     "IOHIDDeviceForceInterfaceRematch"  /* [kc] */
#define kIOHIDDeviceGameControllerSupportKey     "GameControllerSupportedHIDDevice"  /* [kc] closest match */
#define kIOHIDDevicePrivilegedKey                "Privileged"                        /* [kc] */
#define kIOHIDDeviceTypeHeadsetKey               "Headset"                           /* [kc] */
#define kIOHIDDeviceTypeHintKey                  "DeviceTypeHint"                    /* [kc] */
#define kIOHIDDigitizerCollectionDispatchKey     "DigitizerCollectionDispatch"       /* [kc] */
#define kIOHIDEventDriverBlessedUsageKey         "BlessedUsage"                      /* [kc] */
#define kIOHIDEventDriverBlessedUsagePageKey     "BlessedUsagePage"                  /* [kc] */
#define kIOHIDEventDriverBlessedUsagePairsKey    "BlessedUsagePairs"                 /* [kc] */
#define kIOHIDExtendedDataKey                    "ExtendedData"                      /* [kc] */
#define kIOHIDMultipleInterfaceEnabledKey        "MultipleInterfaceEnabled"          /* [kc] */
#define kIOHIDPrimaryVendorUsagesKey             "PrimaryVendorUsages"               /* [kc] */
#define kIOHIDProcessorID                        "HIDProcessorID"                    /* [kc] */
#define kIOHIDProcessorPropertyAccessKey         "HIDProcessorPropertyAccess"        /* [kc] */
#define kIOHIDProcessorPropertyKey               "HIDProcessorPropertyKey"           /* [kc] */
#define kIOHIDProcessorPropertyValue             "HIDProcessorPropertyValue"         /* [kc] */
#define kIOHIDProtectedAccessKey                 "ProtectedAccess"                   /* [kc] */
#define kIOHIDRMDeviceStateKey                   "HIDRMDeviceState"                  /* [kc] */
#define kIOHIDRegisterServiceKey                 "RegisterService"                   /* [kc] */
#define kIOHIDSpatialBluetoothAccessoryKey       "IsSpatialBluetoothHID"             /* [kc] closest match */
#define kIOHIDSupportsInputTopology              "SupportsHIDInputTopology"          /* [kc] */
#define kIOHIDUserDeviceSuspendKey               "Suspend"                           /* [kc] */
#define kIOHIDRequiresTCCAuthorizationKey        "RequiresTCCAuthorization"          /* [name] */
#define kIOHIDSupportsIOFastPathKey              "SupportsIOFastPath"                /* [name] */
#define kIOHIDTimeSyncEnabledKey                 "TimeSyncEnabled"                   /* [name] */
/* brace lists of property names (contents closed): devices message their
 * clients when these change / interfaces copy these from their device */
#define kIOHIDDeviceMessagePropertyUpdateKeys    kIOHIDRMDeviceStateKey              /* [name] */
#define kIOHIDPropagatePropertyKeys              kIOHIDDeviceTypeHintKey             /* [name] */

/* ---- option bits ---- */
enum {
	kIOHIDEventOptionSynthetic                  = 0x00100000,   /* [name] a free IOHIDEventOptions bit; set by nothing here */
	kIOHIDOptionsPrivateTypeNoDroppedReports    = 0x00010000,   /* [name] IOHIDLib open options (private range) */
	kIOHIDOptionsPrivateTypeIgnoreTaskSuspend   = 0x00020000,   /* [name] */
};

/* accessory restricted mode ("HIDRMDeviceState" strings: Allowed, Denied, Approving) */
typedef enum {
	kHIDRMDeviceStateUnknown = 0,
	kHIDRMDeviceStateApproving,
	kHIDRMDeviceStateAllowed,
	kHIDRMDeviceStateDenied,
} HIDRMDeviceState;                                                 /* [name] */

/* usage page in the upper 32 bits, usage in the lower (IOHIDEventDriver.cpp's comment) */
#define IOHIDUsagePairCreate(page, usage) ((((uint64_t)(page)) << 32) | (uint32_t)(usage))

/* ---- Apple vendor usage pages and usages (AppleHIDUsageTables.h) ---- */
enum {
	kHIDPage_AppleVendor            = 0xff00,   /* [known] */
	kHIDPage_AppleVendorKeyboard    = 0xff01,   /* [known] */
	kHIDPage_AppleVendorMouse       = 0xff02,   /* [known] */
	kHIDPage_AppleVendorMotion      = 0xff0c,   /* [known] */
	kHIDPage_AppleVendorTopCase     = 0x00ff,   /* [known] */
	kHIDPage_AppleVendorBattery     = 0xff0d,   /* [name] */
	kHIDPage_AppleVendorMultitouch  = 0xff60,   /* [name] */
	kHIDPage_AppleVendorHIDEvent    = 0xff61,   /* [name] */
	kHIDPage_AppleVendorLED         = 0xff62,   /* [name] */
	kHIDPage_AppleVendorSensor      = 0xff63,   /* [name] */
	kHIDPage_AppleVendorUARP        = 0xff64,   /* [name] */
};
enum {  /* kHIDPage_AppleVendor */
	kHIDUsage_AppleVendor_NXEvent             = 0x17,   /* [known] */
	kHIDUsage_AppleVendor_Message             = 0x23,   /* [name] */
	kHIDUsage_AppleVendor_Perf                = 0x24,   /* [name] */
	kHIDUsage_AppleVendor_DFR                 = 0x25,   /* [name] */
	kHIDUsage_AppleVendor_Payload             = 0x26,   /* [name] */
	kHIDUsage_AppleVendor_MultipleInterfaces  = 0x27,   /* [name] */
};
enum {  /* kHIDPage_AppleVendorKeyboard */
	kHIDUsage_AppleVendorKeyboard_Spotlight          = 0x01,   /* [known] */
	kHIDUsage_AppleVendorKeyboard_Dashboard          = 0x02,   /* [known] */
	kHIDUsage_AppleVendorKeyboard_Function           = 0x03,   /* [known] */
	kHIDUsage_AppleVendorKeyboard_Launchpad          = 0x04,   /* [known] */
	kHIDUsage_AppleVendorKeyboard_Reserved           = 0x0a,   /* [known] */
	kHIDUsage_AppleVendorKeyboard_CapsLockDelayEnable= 0x0b,   /* [known] */
	kHIDUsage_AppleVendorKeyboard_PowerState         = 0x0c,   /* [known] */
	kHIDUsage_AppleVendorKeyboard_Expose_All         = 0x10,   /* [known] */
	kHIDUsage_AppleVendorKeyboard_Expose_Desktop     = 0x11,   /* [known] */
	kHIDUsage_AppleVendorKeyboard_Brightness_Up      = 0x20,   /* [known] */
	kHIDUsage_AppleVendorKeyboard_Brightness_Down    = 0x21,   /* [known] */
	kHIDUsage_AppleVendorKeyboard_Language           = 0x30,   /* [known] */
	kHIDUsage_AppleVendorKeyboard_LongPress          = 0x31,   /* [name] */
};
enum {  /* kHIDPage_AppleVendorTopCase */
	kHIDUsage_AV_TopCase_KeyboardFn          = 0x03,   /* [known] */
	kHIDUsage_AV_TopCase_BrightnessUp        = 0x04,   /* [known] */
	kHIDUsage_AV_TopCase_BrightnessDown      = 0x05,   /* [known] */
	kHIDUsage_AV_TopCase_VideoMirror         = 0x06,   /* [known] */
	kHIDUsage_AV_TopCase_IlluminationToggle  = 0x07,   /* [known] */
	kHIDUsage_AV_TopCase_IlluminationUp      = 0x08,   /* [known] */
	kHIDUsage_AV_TopCase_IlluminationDown    = 0x09,   /* [known] */
};
enum {  /* kHIDPage_AppleVendorHIDEvent: gesture phases */
	kHIDUsage_AppleVendorHIDEvent_PhaseBegan      = 0x01,   /* [name] */
	kHIDUsage_AppleVendorHIDEvent_PhaseChanged    = 0x02,
	kHIDUsage_AppleVendorHIDEvent_PhaseEnded      = 0x03,
	kHIDUsage_AppleVendorHIDEvent_PhaseCancelled  = 0x04,
	kHIDUsage_AppleVendorHIDEvent_PhaseMayBegin   = 0x05,
};
enum {  /* kHIDPage_AppleVendorLED */
	kHIDUsage_AppleVendorLED_Constellation = 0x01,   /* [name] */
};
enum {  /* kHIDPage_AppleVendorMotion */
	kHIDUsage_AppleVendorMotion_Type                                    = 0x01,   /* [name] */
	kHIDUsage_AppleVendorMotion_Path                                    = 0x02,
	kHIDUsage_AppleVendorMotion_Generation                              = 0x03,
	kHIDUsage_AppleVendorMotion_DeviceOrientationTypeAmbiguous          = 0x10,
	kHIDUsage_AppleVendorMotion_DeviceOrientationTypePortrait           = 0x11,
	kHIDUsage_AppleVendorMotion_DeviceOrientationTypePortraitUpsideDown = 0x12,
	kHIDUsage_AppleVendorMotion_DeviceOrientationTypeLandscapeLeft      = 0x13,
	kHIDUsage_AppleVendorMotion_DeviceOrientationTypeLandscapeRight     = 0x14,
	kHIDUsage_AppleVendorMotion_DeviceOrientationTypeFaceUp             = 0x15,
	kHIDUsage_AppleVendorMotion_DeviceOrientationTypeFaceDown           = 0x16,
};
enum {  /* kHIDPage_AppleVendorMultitouch */
	kHIDUsage_AppleVendorMultitouch_TouchCancel  = 0x01,   /* [name] */
	kHIDUsage_AppleVendorMultitouch_UnfilteredX  = 0x02,
	kHIDUsage_AppleVendorMultitouch_UnfilteredY  = 0x03,
	kHIDUsage_AppleVendorMultitouch_SignalSum    = 0x04,
	kHIDUsage_AppleVendorMultitouch_NoiseMetric  = 0x05,
};
enum {  /* kHIDPage_AppleVendorSensor */
	kHIDUsage_AppleVendorSensor_BTSniffOff                      = 0x01,   /* [name] */
	kHIDUsage_AppleVendorSensor_DeviceTimestamp                 = 0x02,
	kHIDUsage_AppleVendorSensor_MeasurementConfidence           = 0x03,
	kHIDUsage_AppleVendorSensor_MeasurementGeneration           = 0x04,
	kHIDUsage_AppleVendorSensor_TimeSyncTimestamp               = 0x05,
	kHIDUsage_AppleVendorSensor_Property_Location_Watch         = 0x06,
	kHIDUsage_AppleVendorSensor_Property_Location_LeftHeadphone = 0x07,
	kHIDUsage_AppleVendorSensor_Property_Location_RightHeadphone= 0x08,
};
enum {  /* kHIDPage_AppleVendorUARP */
	kHIDUsage_AppleVendorUARP_Input = 0x01,   /* [name] */
};
