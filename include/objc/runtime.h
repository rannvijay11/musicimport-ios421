#ifndef _MI_OBJC_RUNTIME_H
#define _MI_OBJC_RUNTIME_H

#ifndef __MI_BOOL_DEFINED
#define __MI_BOOL_DEFINED
typedef signed char BOOL;
#endif
#ifndef YES
#define YES ((BOOL)1)
#define NO  ((BOOL)0)
#endif
#ifndef nil
#define nil ((id)0)
#endif
#ifndef Nil
#define Nil ((Class)0)
#endif

typedef struct objc_class *Class;
typedef struct objc_object { Class isa; } *id;
typedef struct objc_selector *SEL;
typedef id (*IMP)(id, SEL, ...);
typedef struct objc_method *Method;
typedef struct objc_property *objc_property_t;

Class objc_getClass(const char *name);
Class objc_lookUpClass(const char *name);
Class object_getClass(id obj);
const char *class_getName(Class cls);
SEL sel_registerName(const char *name);
const char *sel_getName(SEL sel);
Method class_getInstanceMethod(Class cls, SEL name);
Method class_getClassMethod(Class cls, SEL name);
IMP method_setImplementation(Method method, IMP imp);
IMP method_getImplementation(Method method);
const char *method_getTypeEncoding(Method method);
BOOL class_respondsToSelector(Class cls, SEL sel);

#endif
