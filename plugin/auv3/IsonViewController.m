// SPDX-License-Identifier: MPL-2.0
// The AUv3 extension's principal class: it makes the Audio Unit (IsonAudioUnit.m) and shows the app's face for it
// (macos/PluginBridge.swift: ison_gui_new, the whole app window, the same size).
#import <CoreAudioKit/CoreAudioKit.h>

#import "IsonAudioUnit.h"

extern void *ison_gui_new(void *model);

@interface IsonViewController : AUViewController <AUAudioUnitFactory>
@end

@implementation IsonViewController {
    IsonAudioUnit *_unit;
    BOOL _handedOut;
    NSView *_face;
}

// macOS makes this controller, and loads its view, before the host asks it for the unit, and the host takes the
// view's size then. So the unit (the only component of this extension) is made here, with its face, and the host
// gets that one next.
- (void)loadView
{
    if (!_unit) {
        AudioComponentDescription d = {ISON_AUV3_TYPE, ISON_AUV3_SUBTYPE, ISON_AUV3_MANUFACTURER, 0, 0};
        _unit = [[IsonAudioUnit alloc] initWithComponentDescription:d options:0 error:nil];
    }
    if (_unit && !_face) {
        _face = (__bridge_transfer NSView *)ison_gui_new(_unit.model);
        NSSize s = _face.fittingSize;
        _face.frame = NSMakeRect(0, 0, s.width, s.height);
    }
    NSRect r = _face ? _face.frame : NSMakeRect(0, 0, 400, 300);
    self.view = [[NSView alloc] initWithFrame:r];
    if (_face) [self.view addSubview:_face];
    self.preferredContentSize = r.size;
}

- (AUAudioUnit *)createAudioUnitWithComponentDescription:(AudioComponentDescription)desc error:(NSError **)error
{
    if (_unit && !_handedOut && desc.componentType == ISON_AUV3_TYPE && desc.componentSubType == ISON_AUV3_SUBTYPE &&
        desc.componentManufacturer == ISON_AUV3_MANUFACTURER) {
        _handedOut = YES;
        return _unit;
    }
    // (a unit asked for a second time, or with no view loaded first: a new one; the face stays with the first)
    IsonAudioUnit *u = [[IsonAudioUnit alloc] initWithComponentDescription:desc error:error];
    if (!_unit) _unit = u;
    _handedOut = YES;
    return u;
}

- (void)dealloc
{
    [_face removeFromSuperview]; // (before the unit, and its engine, go)
}

@end
