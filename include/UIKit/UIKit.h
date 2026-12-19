#ifndef _MI_UIKIT_H
#define _MI_UIKIT_H

#import <Foundation/Foundation.h>

@interface UIAlertView : NSObject
- (id)initWithTitle:(NSString *)title
            message:(NSString *)message
           delegate:(id)delegate
  cancelButtonTitle:(NSString *)cancelButtonTitle
  otherButtonTitles:(NSString *)otherButtonTitles, ...;
- (void)show;
@end

#endif
