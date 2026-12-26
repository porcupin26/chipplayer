#include "ios.h"
#import <AVFoundation/AVFoundation.h>
#import <MediaPlayer/MediaPlayer.h>
#import <UIKit/UIKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include <cmath>

namespace {
ui::App* app = nullptr;
bool resumeLater = false;                        // a call or another app has the loudspeaker
std::string told;                                // what the lock screen shows
double anchor = 0;                               // when the tune would have begun, had it played without a break
std::string pictured;
NSMutableArray* watching = nil;

NSString* text(const std::string& s) { return [NSString stringWithUTF8String:s.c_str()] ?: @""; }

UIImage* cover() {
    const int size = 512;
    const auto c = app->cover(size);
    NSMutableData* pixels = [NSMutableData dataWithLength:size_t(size) * size_t(size) * 4];
    auto* to = static_cast<uint32_t*>(pixels.mutableBytes);
    for (size_t i = 0; i < size_t(size) * size_t(size); ++i) to[i] = 0xff000000u | c.pixels()[i];
    CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
    CGContextRef context = CGBitmapContextCreate(to, size_t(size), size_t(size), 8, size_t(size) * 4, space, uint32_t(kCGImageAlphaNoneSkipFirst) | uint32_t(kCGBitmapByteOrder32Little));
    CGImageRef image = context ? CGBitmapContextCreateImage(context) : nullptr; // a copy
    UIImage* result = image ? [UIImage imageWithCGImage:image] : nil;
    if (image) CGImageRelease(image);
    if (context) CGContextRelease(context);
    CGColorSpaceRelease(space);
    return result;
}

void on(MPRemoteCommand* command, void (^action)(MPRemoteCommandEvent*)) {
    [command addTargetWithHandler:^MPRemoteCommandHandlerStatus(MPRemoteCommandEvent* event) {
        if (!app || !app->now().any) return MPRemoteCommandHandlerStatusNoActionableNowPlayingItem;
        action(event);
        return MPRemoteCommandHandlerStatusSuccess;
    }];
}
void watch(NSNotificationName name, void (^action)(NSNotification*)) {
    [watching addObject:[NSNotificationCenter.defaultCenter addObserverForName:name object:nil queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification* n) { if (app) action(n); }]];
}
}

@interface ChipFiles : NSObject <UIDocumentPickerDelegate>
@property(nonatomic, copy) void (^done)(NSArray<NSURL*>*);
@end
@implementation ChipFiles
- (void)documentPicker:(UIDocumentPickerViewController*)picker didPickDocumentsAtURLs:(NSArray<NSURL*>*)urls { self.done(urls); }
@end

namespace ios {
std::string home() { return NSHomeDirectory().fileSystemRepresentation; }

void begin(ui::App& a) {
    app = &a;
    watching = [NSMutableArray array];
    MPRemoteCommandCenter* center = MPRemoteCommandCenter.sharedCommandCenter;
    on(center.playCommand, ^(MPRemoteCommandEvent*) { app->play(true); });
    on(center.pauseCommand, ^(MPRemoteCommandEvent*) { resumeLater = false; app->play(false); });
    on(center.stopCommand, ^(MPRemoteCommandEvent*) { resumeLater = false; app->play(false); });
    on(center.togglePlayPauseCommand, ^(MPRemoteCommandEvent*) { resumeLater = false; app->play(!app->now().playing); });
    on(center.nextTrackCommand, ^(MPRemoteCommandEvent*) { app->skip(1); });
    on(center.previousTrackCommand, ^(MPRemoteCommandEvent*) { app->skip(-1); });
    on(center.changePlaybackPositionCommand, ^(MPRemoteCommandEvent* e) { app->seek(static_cast<MPChangePlaybackPositionCommandEvent*>(e).positionTime); });
    watch(AVAudioSessionInterruptionNotification, ^(NSNotification* n) {
        if ([n.userInfo[AVAudioSessionInterruptionTypeKey] unsignedIntegerValue] == AVAudioSessionInterruptionTypeBegan) {
            resumeLater = app->now().playing;
            app->play(false);
        } else {
            if (resumeLater && ([n.userInfo[AVAudioSessionInterruptionOptionKey] unsignedIntegerValue] & AVAudioSessionInterruptionOptionShouldResume)) app->play(true);
            resumeLater = false;
        }
    });
    watch(AVAudioSessionRouteChangeNotification, ^(NSNotification* n) { // the headphones are out: not everybody around wants to listen
        if ([n.userInfo[AVAudioSessionRouteChangeReasonKey] unsignedIntegerValue] == AVAudioSessionRouteChangeReasonOldDeviceUnavailable) app->play(false);
    });
}

void end() {
    for (id w in watching) [NSNotificationCenter.defaultCenter removeObserver:w];
    watching = nil;
    app = nullptr;
}

void show(ui::App& a) {
    const auto n = a.now();
    const double t = NSProcessInfo.processInfo.systemUptime, from = n.position - (n.playing ? t : 0);
    const auto all = n.title + "\n" + n.author + "\n" + n.format + "\n" + std::to_string(n.song) + "/" + std::to_string(n.songs) + "/" + std::to_string(int(n.length)) +
                     (n.playing ? "P" : "p") + (n.next ? "N" : "n") + (n.previous ? "B" : "b") + (n.any ? "A" : "a");
    if (all == told && std::abs(from - anchor) < 1.5) return; // the position goes on by itself there
    told = all;
    anchor = from;
    MPRemoteCommandCenter* center = MPRemoteCommandCenter.sharedCommandCenter;
    center.nextTrackCommand.enabled = n.next;
    center.previousTrackCommand.enabled = n.previous;
    MPNowPlayingInfoCenter* info = MPNowPlayingInfoCenter.defaultCenter;
    if (!n.any) { info.nowPlayingInfo = nil; return; }
    static MPMediaItemArtwork* artwork = nil;
    if (const auto what = n.format + "\n" + n.title; what != pictured || !artwork) {
        pictured = what;
        UIImage* image = cover();
        artwork = image ? [[MPMediaItemArtwork alloc] initWithBoundsSize:image.size requestHandler:^UIImage*(CGSize) { return image; }] : nil;
    }
    NSMutableDictionary* d = [NSMutableDictionary dictionaryWithDictionary:@{
        MPMediaItemPropertyTitle: text(n.title), MPMediaItemPropertyArtist: text(n.author), MPMediaItemPropertyPlaybackDuration: @(n.length),
        MPNowPlayingInfoPropertyElapsedPlaybackTime: @(n.position), MPNowPlayingInfoPropertyPlaybackRate: @(n.playing ? 1. : 0.)}];
    if (n.songs > 1) d[MPMediaItemPropertyAlbumTitle] = [NSString stringWithFormat:@"Tune %d of %d", n.song, n.songs];
    if (artwork) d[MPMediaItemPropertyArtwork] = artwork;
    info.nowPlayingInfo = d;
}

void loud() { // SDL lets others play along, and an app that does so gets no place on the lock screen
    NSError* error = nil;
    if (![AVAudioSession.sharedInstance setCategory:AVAudioSessionCategoryPlayback mode:AVAudioSessionModeDefault options:0 error:&error]) NSLog(@"ChipPlayer: %@", error);
}

void rest(double seconds) { @autoreleasepool { CFRunLoopRunInMode(kCFRunLoopDefaultMode, seconds, true); } }

void pickFiles(std::function<void(std::vector<std::string>)> then) {
    UIViewController* top = nil;
    for (UIScene* s in UIApplication.sharedApplication.connectedScenes)
        if ([s isKindOfClass:UIWindowScene.class]) for (UIWindow* w in static_cast<UIWindowScene*>(s).windows) if (!top || w.isKeyWindow) top = w.rootViewController;
    while (top.presentedViewController) top = top.presentedViewController;
    if (!top) return;
    static ChipFiles* files = nil;               // the picker does not hold on to it
    files = [ChipFiles new];
    files.done = ^(NSArray<NSURL*>* urls) {
        std::vector<std::string> paths;
        for (NSURL* u in urls) if (u.fileURL) paths.emplace_back(u.fileSystemRepresentation);
        then(std::move(paths));
    };
    UIDocumentPickerViewController* picker = [[UIDocumentPickerViewController alloc] initForOpeningContentTypes:@[UTTypeData] asCopy:YES]; // hardly any tune has a type of its own
    picker.allowsMultipleSelection = YES;
    picker.delegate = files;
    [top presentViewController:picker animated:YES completion:nil];
}
}
