#include "net/http.h"
#import <Foundation/Foundation.h>

@interface ChipTransfer : NSObject <NSURLSessionDataDelegate>
@property(nonatomic) NSMutableData* body;
@property(nonatomic) NSHTTPURLResponse* response;
@property(nonatomic) NSError* error;
@property(nonatomic) NSUInteger limit;
@property(nonatomic) BOOL tooLong;
@property(nonatomic) dispatch_semaphore_t done;
@end
@implementation ChipTransfer
- (void)URLSession:(NSURLSession*)session task:(NSURLSessionTask*)task willPerformHTTPRedirection:(NSHTTPURLResponse*)response newRequest:(NSURLRequest*)request completionHandler:(void (^)(NSURLRequest*))handler {
    self.response = response;
    handler(nil);
}
- (void)URLSession:(NSURLSession*)session dataTask:(NSURLSessionDataTask*)task didReceiveResponse:(NSURLResponse*)response completionHandler:(void (^)(NSURLSessionResponseDisposition))handler {
    if ([response isKindOfClass:NSHTTPURLResponse.class]) self.response = (NSHTTPURLResponse*)response;
    handler(NSURLSessionResponseAllow);
}
- (void)URLSession:(NSURLSession*)session dataTask:(NSURLSessionDataTask*)task didReceiveData:(NSData*)data {
    if (self.body.length + data.length > self.limit) { self.tooLong = YES; [task cancel]; return; }
    [self.body appendData:data];
}
- (void)URLSession:(NSURLSession*)session task:(NSURLSessionTask*)task didCompleteWithError:(NSError*)error {
    self.error = error;
    dispatch_semaphore_signal(self.done);
}
@end

namespace net {
Response get(const std::string& url, const Headers& headers, size_t limit, const std::atomic<bool>& cancel) {
    @autoreleasepool {
        Response r;
        NSURL* address = [NSURL URLWithString:[NSString stringWithUTF8String:url.c_str()]];
        if (!address) { r.error = "The address is not valid"; return r; }
        NSMutableURLRequest* request = [NSMutableURLRequest requestWithURL:address cachePolicy:NSURLRequestReloadIgnoringLocalCacheData timeoutInterval:30];
        [request setValue:@"ChipPlayer/" CHIPPLAYER_VERSION forHTTPHeaderField:@"User-Agent"];
        for (const auto& [name, value] : headers) [request setValue:[NSString stringWithUTF8String:value.c_str()] forHTTPHeaderField:[NSString stringWithUTF8String:name.c_str()]];
        ChipTransfer* transfer = [ChipTransfer new];
        transfer.body = [NSMutableData new];
        transfer.limit = limit;
        transfer.done = dispatch_semaphore_create(0);
        NSURLSession* session = [NSURLSession sessionWithConfiguration:NSURLSessionConfiguration.ephemeralSessionConfiguration delegate:transfer delegateQueue:nil];
        NSURLSessionDataTask* task = [session dataTaskWithRequest:request];
        [task resume];
        while (dispatch_semaphore_wait(transfer.done, dispatch_time(DISPATCH_TIME_NOW, 100 * NSEC_PER_MSEC)))
            if (cancel) [task cancel];
        [session finishTasksAndInvalidate];
        if (transfer.tooLong) { r.error = "The answer is too long"; return r; }
        if (transfer.error || !transfer.response) {
            const char* text = transfer.error.localizedDescription.UTF8String;
            r.error = text ? text : "No answer";
            return r;
        }
        r.status = int(transfer.response.statusCode);
        if (NSString* to = [transfer.response valueForHTTPHeaderField:@"Location"]) r.redirect = to.UTF8String;
        const auto* bytes = static_cast<const uint8_t*>(transfer.body.bytes);
        r.body.assign(bytes, bytes + transfer.body.length);
        return r;
    }
}
}
