// SPDX-License-Identifier: MPL-2.0
// Ison as an Audio Unit v3 (an app extension inside Ison.app): IsonAudioUnit.m.
#import <AudioToolbox/AudioToolbox.h>

NS_ASSUME_NONNULL_BEGIN

// The component this is: an instrument, apart from the Audio Unit v2 (aumu Ison AkTM), so both can be installed.
#define ISON_AUV3_TYPE 'aumu'
#define ISON_AUV3_SUBTYPE 'Isn3'
#define ISON_AUV3_MANUFACTURER 'AkTM'

@interface IsonAudioUnit : AUAudioUnit
/// The app's model of this instance (macos/PluginBridge.swift: ison_model_new), for its window.
@property (nonatomic, readonly) void *model;
@end

NS_ASSUME_NONNULL_END
