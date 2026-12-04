// SPDX-License-Identifier: MPL-2.0
// The AUv3 extension's entry point: the system's app extension main, which makes IsonViewController (Info.plist:
// NSExtensionPrincipalClass) when a host loads the Audio Unit.
#import <Foundation/Foundation.h>

extern int NSExtensionMain(int argc, char *argv[]);

int main(int argc, char *argv[])
{
    (void)NSClassFromString(@"IsonViewController"); // (the principal class, found by name)
    return NSExtensionMain(argc, argv);
}
