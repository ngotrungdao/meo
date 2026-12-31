#import <UIKit/UIKit.h>

unsigned msdl_editor(void);
void msdl_preedit(unsigned, const char *, size_t);

/* UIKit already delivers committed text via SDL. Forward only the marked
   range for composition feedback, without retaining a field or controller. */
static id observer;
#ifdef WB_CHECKS
static id beginEditing, keyboardShown;
#endif
void wb_ios_start(void) {
    NSCAssert([NSThread isMainThread] && !observer, @"invalid workbench start");
    __block unsigned pending = 0;
    observer = [NSNotificationCenter.defaultCenter
        addObserverForName:UITextFieldTextDidChangeNotification object:nil queue:nil
        usingBlock:^(NSNotification *note) {
            unsigned ticket = msdl_editor();
            UITextField *field = note.object;
            if (!ticket || !field.isFirstResponder) return;
            UITextRange *range = field.markedTextRange;
            if (range) {
                NSData *bytes = [[field textInRange:range] dataUsingEncoding:NSUTF8StringEncoding];
                if (bytes.length) msdl_preedit(ticket,bytes.bytes,bytes.length);
                pending = ticket;
            } else if (pending == ticket) {
                msdl_preedit(ticket,"",0);
                pending = 0;
            }
        }];
#ifdef WB_CHECKS
    // Exercise the platform text-input protocol on SDL's actual responder.
    // A US keyboard can commit ordinary letters without ever marking them.
    if (getenv("WB_MARK")) {
        __block __weak UITextField *active;
        beginEditing = [NSNotificationCenter.defaultCenter
            addObserverForName:UITextFieldTextDidBeginEditingNotification object:nil queue:nil
            usingBlock:^(NSNotification *note) { active = note.object; }];
        keyboardShown = [NSNotificationCenter.defaultCenter
            addObserverForName:UIKeyboardDidShowNotification object:nil queue:nil
            usingBlock:^(NSNotification *note) {
                UITextField *field = active;
                if (!field.isFirstResponder || !msdl_editor()) return;
                [field setMarkedText:@"e" selectedRange:NSMakeRange(1,0)];
                [field insertText:@"é"];
                active = nil;
            }];
    }
#endif
}

void wb_ios_stop(void) {
    [NSNotificationCenter.defaultCenter removeObserver:observer];
    observer = nil;
#ifdef WB_CHECKS
    if (beginEditing) [NSNotificationCenter.defaultCenter removeObserver:beginEditing];
    if (keyboardShown) [NSNotificationCenter.defaultCenter removeObserver:keyboardShown];
    beginEditing = keyboardShown = nil;
#endif
}
