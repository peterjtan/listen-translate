// Objective-C++ (C++ plus Objective-C), needed for Apple's CATapDescription class.
// The @{...} and @[...] syntax creates Apple dictionaries and arrays.

#include "audio/MacSystemAudioTap.h"

#import <CoreAudio/AudioHardwareTapping.h>
#import <CoreAudio/CATapDescription.h>
#import <CoreAudio/CoreAudio.h>
#import <Foundation/Foundation.h>
#include "Problems.h"

#include <atomic>
#include <stdexcept>
#include <unistd.h>

namespace {

// Gives each virtual device a unique id within this process.
std::atomic<int> s_nextTapNumber = 1;

void throwIfError(OSStatus status, const std::string& whatWeWereDoing) {
    if (status != noErr) {
        // Usually the "System Audio Recording" permission is missing.
        throw UserFacingError(
            "Can't record system audio. Allow it in System Settings > Privacy & Security > "
            "Screen & System Audio Recording.",
            whatWeWereDoing + " failed (OSStatus " + std::to_string(status) + ")"
        );
    }
}

} // namespace

MacSystemAudioTap::MacSystemAudioTap(const std::string& outputDeviceUid) {
    // 1. A "tap" copies the audio that apps play (they still play it normally).
    CATapDescription* description = nil;
    if (outputDeviceUid.empty()) {
        // Everything any app plays, mixed to stereo.
        description = [[CATapDescription alloc] initStereoGlobalTapButExcludeProcesses:@[]];
    } else {
        NSString* deviceUid = [NSString stringWithUTF8String:outputDeviceUid.c_str()];
        description = [[CATapDescription alloc] initWithProcesses:@[]
                                                     andDeviceUID:deviceUid
                                                       withStream:0];
        description.exclusive = YES; // with an empty process list this means "all processes"
    }
    description.name = @"listen-translate";
    description.privateTap = YES;
    description.muteBehavior = CATapUnmuted;

    AudioObjectID tap = kAudioObjectUnknown;
    throwIfError(AudioHardwareCreateProcessTap(description, &tap), "Creating the audio tap");
    m_tap = tap;

    // 2. Core Audio can't record from a tap directly; it has to be wrapped in a (private,
    //    invisible to other apps) "aggregate device", which then acts as an input device.
    int tapNumber = s_nextTapNumber++;
    NSString* uid = [NSString stringWithFormat:@"listen-translate.tap.%d.%d", getpid(), tapNumber];
    NSDictionary* deviceSettings = @{
        @kAudioAggregateDeviceNameKey : @"listen-translate system audio",
        @kAudioAggregateDeviceUIDKey : uid,
        @kAudioAggregateDeviceIsPrivateKey : @YES,
        @kAudioAggregateDeviceTapAutoStartKey : @YES,
        @kAudioAggregateDeviceTapListKey : @[
            @{
                @kAudioSubTapUIDKey : description.UUID.UUIDString,
                @kAudioSubTapDriftCompensationKey : @YES,
            },
        ],
    };

    AudioObjectID aggregateDevice = kAudioObjectUnknown;
    OSStatus status = AudioHardwareCreateAggregateDevice(
        (__bridge CFDictionaryRef)deviceSettings,
        &aggregateDevice
    );
    if (status != noErr) {
        AudioHardwareDestroyProcessTap(m_tap);
        throwIfError(status, "Creating the virtual audio device");
    }
    m_aggregateDevice = aggregateDevice;
    m_inputDeviceUid = uid.UTF8String;
}

MacSystemAudioTap::~MacSystemAudioTap() {
    AudioHardwareDestroyAggregateDevice(m_aggregateDevice);
    AudioHardwareDestroyProcessTap(m_tap);
}

std::string MacSystemAudioTap::inputDeviceUid() const {
    return m_inputDeviceUid;
}
