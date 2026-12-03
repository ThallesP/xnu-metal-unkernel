#import <Foundation/Foundation.h>
#import <objc/runtime.h>
int main(void) { @autoreleasepool {
  unsigned n = 0; Class *cl = objc_copyClassList(&n); unsigned long acc = 0; unsigned used = 0;
  for (unsigned i = 0; i < n; i++) {
    Class c = cl[i]; const char *nm = class_getName(c);
    if (strncmp(nm, "NS", 2) || strstr(nm, "Proxy") || strstr(nm, "_NS") ) continue;
    if (!class_getSuperclass(c)) continue;
    if (!class_respondsToSelector(object_getClass(c), @selector(hash))) continue;
    acc += [c hash] + [c isSubclassOfClass:[NSObject class]] + [c instancesRespondToSelector:@selector(copy)] + [[c description] length];
    acc += [c respondsToSelector:@selector(alloc)]; used++;
  }
  NSMutableArray *a = [NSMutableArray array];
  for (int i = 0; i < 200; i++) { [a addObject:@{@"k": @(i), @"s": [NSString stringWithFormat:@"v%d", i], @"d": [NSDate dateWithTimeIntervalSince1970:i], @"u": [NSURL URLWithString:@"http://a/b"]}]; }
  NSData *d = [NSJSONSerialization dataWithJSONObject:@[@1,@"x",@{@"a":@[@1,@2]}] options:0 error:nil];
  id o = [NSJSONSerialization JSONObjectWithData:d options:0 error:nil];
  NSAttributedString *as = [[NSAttributedString alloc] initWithString:@"hello" attributes:@{}]; acc += as.length;
  NSArray *s = [a sortedArrayUsingComparator:^NSComparisonResult(id x, id y){ return [x[@"k"] compare:y[@"k"]]; }];
  acc += s.count + [o count] + [[NSCalendar currentCalendar] component:NSCalendarUnitYear fromDate:[NSDate date]] + [[NSLocale currentLocale] localeIdentifier].length;
  printf("classes %u used %u acc %lu\n", n, used, acc);
} return 0; }
