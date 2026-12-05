#import <Foundation/Foundation.h>

#include <string>

NSString* _Nullable game_option(NSString* _Nullable gameDirectory, const std::string& section, const std::string& key);
void set_game_option(NSString* _Nullable gameDirectory, const std::string& section, const std::string& key,
                     NSString* _Nonnull value);
NSString* _Nonnull game_option_number(float value);
