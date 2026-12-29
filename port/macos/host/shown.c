/* port/macos/host/shown.c: a finished picture drawn into the window by the graphics chip, from the very memory it lies in.

   The window library takes a picture by copying it into a texture of its own. At 3840 x 2160 that is 32 MB, which takes
   the game's thread over 2 of the 8.3 ms that a picture has with 120 a second. On Apple's chips the processor and the
   graphics chip share their memory, so here the chip reads the picture where it is: port_mac_show hands it over in some
   hundredths of a millisecond. The memory must then stay as it is until the chip has read it (port_mac_show_reads).

   Start at port_mac_show, which window_library_draw.c calls before the library's own way. It answers 0 where this way does
   not go (another chip, memory that does not begin at a page, HALO2_PORT_MACOS_SHOW=0), and the library's way follows.

   Metal is called through the Objective-C runtime's own functions, opened by name, as the other files here do. */
#include <CoreFoundation/CoreFoundation.h>
#include <CoreGraphics/CoreGraphics.h>
#include <dlfcn.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "window.h"

#define PICTURES 8                /* the memories known, as many as window_frames.h has and more */
#define BGRA8 80                  /* MTLPixelFormatBGRA8Unorm */
#define APPLE_CHIPS 1002          /* MTLGPUFamilyApple2: every Mac with a chip of Apple's */

typedef void *object;
typedef struct { double red, green, blue, alpha; } colour;
typedef struct { double x, y, width, height, near, far; } viewport;

static object (*class_of)(const char *);
static void *(*name_of)(const char *);
static void *send;                /* objc_msgSend, called by the type of each message */
static object (*pool_begin)(void);
static void (*pool_end)(object);
#define SAY(type, ...) ((type(*)(object, void *, ##__VA_ARGS__))send)
#define NAMED(text) ({ static void *name; if (!name) name = name_of(text); name; })

static struct picture {
    const void *pixels;
    unsigned width, height, pitch;
    object buffer, texture;
    int reads;                    /* the pictures that the chip still draws from it */
} pictures[PICTURES];

static object device, queue, pipeline;
static unsigned long row_step;    /* a texture over a buffer begins each row at a multiple of this */

static const char shaders[] =
    "#include <metal_stdlib>\n"
    "using namespace metal;\n"
    "struct corner { float4 at [[position]]; float2 place; };\n"
    "vertex corner shown_corner(uint n [[vertex_id]]) {\n"
    "    float2 const p = float2(n & 1, n >> 1);\n"
    "    return { float4(2 * p.x - 1, 1 - 2 * p.y, 0, 1), p };\n"
    "}\n"
    "fragment float4 shown_pixel(corner c [[stage_in]], texture2d<float> picture [[texture(0)]]) {\n"
    "    constexpr sampler s(filter::linear, address::clamp_to_edge);\n"
    "    return float4(picture.sample(s, c.place).rgb, 1);\n"
    "}\n";

static object text_of(const char *text)
{
    return SAY(object, const char *)(class_of("NSString"), NAMED("stringWithUTF8String:"), text);
}

/* the queue and the pipeline, made at the first picture: 1, or 0 where they cannot be */
static int begin(object layer)
{
    static int state;
    const char *const asked = getenv("HALO2_PORT_MACOS_SHOW");
    void *const runtime = state ? NULL : dlopen("/usr/lib/libobjc.A.dylib", RTLD_NOW);
    object library, wanted, target, failed = NULL;
    if (state)
        return state > 0;
    state = -1;
    if (!runtime || (asked && !strcmp(asked, "0")))
        return 0;
    class_of = dlsym(runtime, "objc_getClass");
    name_of = dlsym(runtime, "sel_registerName");
    send = dlsym(runtime, "objc_msgSend");
    pool_begin = dlsym(runtime, "objc_autoreleasePoolPush");
    pool_end = dlsym(runtime, "objc_autoreleasePoolPop");
    if (!class_of || !name_of || !send || !pool_begin || !pool_end)
        return 0;
    object const pool = pool_begin();
    device = SAY(object)(layer, NAMED("device"));
    if (device && SAY(unsigned long)(layer, NAMED("pixelFormat")) == BGRA8 &&
        SAY(signed char, long)(device, NAMED("supportsFamily:"), APPLE_CHIPS)) {
        library = SAY(object, object, object, object *)(device, NAMED("newLibraryWithSource:options:error:"), text_of(shaders),
                                                        NULL, &failed);
        wanted = SAY(object)(class_of("MTLRenderPipelineDescriptor"), NAMED("new"));
        if (library && wanted) {
            object const corner = SAY(object, object)(library, NAMED("newFunctionWithName:"), text_of("shown_corner"));
            object const pixel = SAY(object, object)(library, NAMED("newFunctionWithName:"), text_of("shown_pixel"));
            SAY(void, object)(wanted, NAMED("setVertexFunction:"), corner);
            SAY(void, object)(wanted, NAMED("setFragmentFunction:"), pixel);
            target = SAY(object, unsigned long)(SAY(object)(wanted, NAMED("colorAttachments")),
                                                NAMED("objectAtIndexedSubscript:"), 0);
            SAY(void, unsigned long)(target, NAMED("setPixelFormat:"), BGRA8);
            pipeline = SAY(object, object, object *)(device, NAMED("newRenderPipelineStateWithDescriptor:error:"), wanted, &failed);
            queue = SAY(object)(device, NAMED("newCommandQueue"));
            row_step = SAY(unsigned long, unsigned long)(device, NAMED("minimumLinearTextureAlignmentForPixelFormat:"), BGRA8);
        }
    }
    pool_end(pool);
    if (pipeline && queue && row_step)
        state = 1;
    else
        fputs("port window: the graphics chip cannot read the pictures where they are; the window library copies them\n", stderr);
    return state > 0;
}

static struct picture *picture_at(const void *pixels)
{
    for (int i = 0; i < PICTURES; i++)
        if (pictures[i].pixels == pixels)
            return &pictures[i];
    return NULL;
}

/* whether the chip has still to read a picture from this memory */
int port_mac_show_reads(const void *pixels)
{
    struct picture *const known = pixels ? picture_at(pixels) : NULL;
    return known && __atomic_load_n(&known->reads, __ATOMIC_ACQUIRE) > 0;
}


/* The place in the window that a picture is drawn into comes from the system, which may keep it back for as long as a second:
   while the window is covered, or while something else takes the screen's pictures. The game does not stand still for that.
   A thread of its own waits, and the newest picture takes the place of one that still waits */
static struct showing { object layer; struct picture *picture; int x, y; unsigned width, height; } waiting;
static pthread_mutex_t show_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t show_more = PTHREAD_COND_INITIALIZER;

static void let_go(struct picture *picture)
{
    __atomic_sub_fetch(&picture->reads, 1, __ATOMIC_ACQ_REL);
}

/* the memory is let go: what was made over it goes too, once the chip has read it. (The system keeps a place back for a
   second at most) */
void port_mac_show_forget(const void *pixels)
{
    struct picture *const known = pixels ? picture_at(pixels) : NULL;
    if (!known)
        return;
    pthread_mutex_lock(&show_lock);
    int const waits = waiting.picture == known;
    if (waits)
        waiting.picture = NULL;
    pthread_mutex_unlock(&show_lock);
    if (waits)
        let_go(known);
    for (int tries = 0; tries < 3000 && port_mac_show_reads(pixels); tries++)
        usleep(1000);
    SAY(void)(known->texture, NAMED("release"));
    SAY(void)(known->buffer, NAMED("release"));
    memset(known, 0, sizeof(*known));
}

/* the memory as a texture of the chip's, made at its first picture; NULL where that cannot be */
static struct picture *picture_of(const void *pixels, unsigned width, unsigned height, unsigned pitch)
{
    struct picture *known = picture_at(pixels);
    unsigned long const page = (unsigned long)getpagesize(), bytes = ((unsigned long)pitch * height + page - 1) / page * page;
    if (known && known->width == width && known->height == height && known->pitch == pitch)
        return known;
    if (known)
        port_mac_show_forget(pixels);
    known = picture_at(NULL);
    if (!known || (uintptr_t)pixels % page || pitch % row_step)
        return NULL;
    object const buffer = SAY(object, const void *, unsigned long, unsigned long, object)(
        device, NAMED("newBufferWithBytesNoCopy:length:options:deallocator:"), pixels, bytes, 0, NULL);
    object const about = SAY(object, unsigned long, unsigned long, unsigned long, signed char)(
        class_of("MTLTextureDescriptor"), NAMED("texture2DDescriptorWithPixelFormat:width:height:mipmapped:"), BGRA8, width,
        height, 0);
    object const texture = buffer ? SAY(object, object, unsigned long, unsigned long)(
        buffer, NAMED("newTextureWithDescriptor:offset:bytesPerRow:"), about, 0, pitch) : NULL;
    if (!texture) {
        if (buffer)
            SAY(void)(buffer, NAMED("release"));
        return NULL;
    }
    *known = (struct picture){pixels, width, height, pitch, buffer, texture, 0};
    return known;
}

static void draw(struct showing const *now)
{
    object const shown = SAY(object)(now->layer, NAMED("nextDrawable"));
    object const commands = shown ? SAY(object)(queue, NAMED("commandBuffer")) : NULL;
    struct picture *const picture = now->picture;
    if (!commands) {   /* (without a place to draw in, a hidden window's, the picture is left out) */
        let_go(picture);
        return;
    }
    object const pass = SAY(object)(class_of("MTLRenderPassDescriptor"), NAMED("renderPassDescriptor"));
    object const target = SAY(object, unsigned long)(SAY(object)(pass, NAMED("colorAttachments")),
                                                     NAMED("objectAtIndexedSubscript:"), 0);
    SAY(void, object)(target, NAMED("setTexture:"), SAY(object)(shown, NAMED("texture")));
    SAY(void, unsigned long)(target, NAMED("setLoadAction:"), 2);    /* MTLLoadActionClear */
    SAY(void, unsigned long)(target, NAMED("setStoreAction:"), 1);   /* MTLStoreActionStore */
    SAY(void, colour)(target, NAMED("setClearColor:"), (colour){0, 0, 0, 1});
    object const encoder = SAY(object, object)(commands, NAMED("renderCommandEncoderWithDescriptor:"), pass);
    if (now->width && now->height) {
        SAY(void, viewport)(encoder, NAMED("setViewport:"), (viewport){now->x, now->y, now->width, now->height, 0, 1});
        SAY(void, object)(encoder, NAMED("setRenderPipelineState:"), pipeline);
        SAY(void, object, unsigned long)(encoder, NAMED("setFragmentTexture:atIndex:"), picture->texture, 0);
        SAY(void, unsigned long, unsigned long, unsigned long)(encoder, NAMED("drawPrimitives:vertexStart:vertexCount:"), 4, 0,
                                                               4);   /* MTLPrimitiveTypeTriangleStrip */
    }
    SAY(void)(encoder, NAMED("endEncoding"));
    SAY(void, object)(commands, NAMED("presentDrawable:"), shown);
    SAY(void, void (^)(object))(commands, NAMED("addCompletedHandler:"), ^(object done) {
        (void)done;
        let_go(picture);
    });
    SAY(void)(commands, NAMED("commit"));
}

static void *show_thread(void *unused)
{
    (void)unused;
    pthread_setname_np("window pictures");
    pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);
    for (;;) {
        struct showing now;
        pthread_mutex_lock(&show_lock);
        while (!waiting.picture)
            pthread_cond_wait(&show_more, &show_lock);
        now = waiting;
        waiting.picture = NULL;
        pthread_mutex_unlock(&show_lock);
        object const pool = pool_begin();
        draw(&now);
        pool_end(pool);
    }
    return NULL;
}

/* A picture drawn at (x, y) of the window's inside, in the display's pixels, and black round it. LAYER: the window's Metal
   layer. PIXELS must stay as they are while port_mac_show_reads says so. 1, or 0 for the library's own way */
int port_mac_show(void *layer, const void *pixels, unsigned width, unsigned height, unsigned pitch, int x, int y, unsigned to_width,
                  unsigned to_height)
{
    struct picture *known;
    if (!layer || !begin(layer))
        return 0;
    object const pool = pool_begin();
    known = picture_of(pixels, width, height, pitch);
    if (!known) {
        pool_end(pool);
        return 0;
    }
    static int threads = -1;
    struct showing now = {layer, known, x, y, to_width, to_height};
    if (threads < 0) {
        pthread_t thread;
        threads = !pthread_create(&thread, NULL, show_thread, NULL);
        if (threads)
            pthread_detach(thread);
    }
    __atomic_add_fetch(&known->reads, 1, __ATOMIC_ACQ_REL);
    if (threads) {
        pthread_mutex_lock(&show_lock);
        struct picture *const older = waiting.picture;
        waiting = now;
        pthread_cond_signal(&show_more);
        pthread_mutex_unlock(&show_lock);
        if (older)
            let_go(older);
    } else
        draw(&now);
    pool_end(pool);
    return 1;
}
