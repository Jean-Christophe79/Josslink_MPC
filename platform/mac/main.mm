// Simulateur Mac de MPCSeq : l'écran de la MPC à gauche, pads et boutons à droite.
// Uniquement les frameworks du système (Cocoa, AudioToolbox).
#import <Cocoa/Cocoa.h>
#import <AudioToolbox/AudioToolbox.h>
#import <CoreAudio/CoreAudio.h>
#import <CoreMIDI/CoreMIDI.h>
#include <unistd.h>
#include <atomic>
#include <thread>
#include <mutex>
#include <memory>
#include <vector>
#include <string>
#include "../../core/app.h"

namespace {

const int PANEL_W = 560;
const int SIM_W = App::W + PANEL_W, SIM_H = App::H;
const int PAD_SIZE = 124, PAD_GAP = 10, PAD_X = App::W + 17, PAD_Y = 262;

struct SimButton { Box r; Btn b; const char* label; };
const SimButton BUTTONS[] = {
    {{App::W + 22, 50, 160, 56}, Btn::REC, "REC"},
    {{App::W + 194, 50, 160, 56}, Btn::STOP, "STOP"},
    {{App::W + 366, 50, 160, 56}, Btn::PLAY, "PLAY"},
    {{App::W + 22, 118, 160, 56}, Btn::TRACK_PREV, "◀ Piste"},
    {{App::W + 194, 118, 160, 56}, Btn::TRACK_NEXT, "Piste ▶"},
    {{App::W + 366, 118, 160, 56}, Btn::LAUNCH, "Lancer"},
    {{App::W + 22, 186, 160, 56}, Btn::SCENE_PREV, "▲ Scène"},
    {{App::W + 194, 186, 160, 56}, Btn::SCENE_NEXT, "▼ Scène"},
    {{App::W + 366, 186, 160, 56}, Btn::VIEW, "Vue"},
};
// Touches physiques (identiques en AZERTY et QWERTY) : 4 rangées du clavier = 4 rangées de pads.
const char* PAD_KEYS[16] = {"W", "X", "C", "V", "Q", "S", "D", "F", "A", "Z", "E", "R", "1", "2", "3", "4"};

Box padRect(int pad) {
    int row = 3 - pad / 4, col = pad % 4;
    return {PAD_X + col * (PAD_SIZE + PAD_GAP), PAD_Y + row * (PAD_SIZE + PAD_GAP), PAD_SIZE, PAD_SIZE};
}

int padForKeyCode(unsigned short k) {
    switch (k) {
        case 6: return 0;  case 7: return 1;  case 8: return 2;  case 9: return 3;     // W X C V
        case 0: return 4;  case 1: return 5;  case 2: return 6;  case 3: return 7;     // Q S D F
        case 12: return 8; case 13: return 9; case 14: return 10; case 15: return 11;  // A Z E R
        case 18: return 12; case 19: return 13; case 20: return 14; case 21: return 15; // 1 2 3 4
        default: return -1;
    }
}

OSStatus renderCallback(void* ref, AudioUnitRenderActionFlags*, const AudioTimeStamp*, UInt32,
                        UInt32 frames, AudioBufferList* io) {
    static_cast<Engine*>(ref)->render((float*)io->mBuffers[0].mData, (int)frames);
    return noErr;
}

// Entrée audio : périphérique d'entrée par défaut du Mac, à sa fréquence native.
struct InputCtx {
    AudioComponentInstance unit = nullptr;
    Engine* engine = nullptr;
    UInt32 channels = 2;
    Float64 rate = 48000;
    std::vector<float> raw, lr;
};
InputCtx gInput;

// MIDI : convertit les paquets UMP (protocole MIDI 1.0) en octets MIDI classiques.
std::vector<uint8_t> umpToBytes(const MIDIEventList* list) {
    std::vector<uint8_t> out;
    const MIDIEventPacket* p = &list->packet[0];
    for (UInt32 i = 0; i < list->numPackets; i++) {
        for (UInt32 w = 0; w < p->wordCount;) {
            uint32_t word = p->words[w];
            int mt = (int)(word >> 28);
            static const int SIZE[16] = {1, 1, 1, 2, 2, 4, 1, 1, 2, 2, 2, 3, 3, 4, 4, 4};
            if (mt == 2) {   // message de canal MIDI 1.0
                uint8_t st = (word >> 16) & 0xFF;
                out.push_back(st);
                out.push_back((word >> 8) & 0x7F);
                int t = st & 0xF0;
                if (t != 0xC0 && t != 0xD0) out.push_back(word & 0x7F);
            }
            w += SIZE[mt];
        }
        p = MIDIEventPacketNext(p);
    }
    return out;
}

OSStatus inputCallback(void*, AudioUnitRenderActionFlags* flags, const AudioTimeStamp* ts, UInt32 bus,
                       UInt32 frames, AudioBufferList*) {
    InputCtx& c = gInput;
    if (c.raw.size() < frames * c.channels) c.raw.resize(frames * c.channels);
    if (c.lr.size() < frames * 2) c.lr.resize(frames * 2);
    AudioBufferList abl;
    abl.mNumberBuffers = 1;
    abl.mBuffers[0].mNumberChannels = c.channels;
    abl.mBuffers[0].mDataByteSize = frames * c.channels * sizeof(float);
    abl.mBuffers[0].mData = c.raw.data();
    if (AudioUnitRender(c.unit, flags, ts, bus, frames, &abl) != noErr) return noErr;
    for (UInt32 i = 0; i < frames; i++) {
        c.lr[2 * i] = c.raw[i * c.channels];
        c.lr[2 * i + 1] = c.raw[i * c.channels + (c.channels > 1 ? 1 : 0)];
    }
    c.engine->feedInput(c.lr.data(), (int)frames, (float)c.rate);
    return noErr;
}

}  // namespace

@interface SimView : NSView {
@public
    Engine* engine;
    App* app;
    std::unique_ptr<Canvas> sim;
    int mousePad;          // pad tenu à la souris
    int mouseButton;       // bouton tenu à la souris
    BOOL mouseOnScreen;
}
@end

@implementation SimView

- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstResponder { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent*)e { return YES; }

- (NSPoint)simPoint:(NSEvent*)e {
    NSPoint p = [self convertPoint:e.locationInWindow fromView:nil];
    NSRect b = self.bounds;
    return NSMakePoint(p.x * SIM_W / b.size.width, p.y * SIM_H / b.size.height);
}

- (void)compose {
    app->render();
    Canvas& c = *sim;
    c.blit(app->screen(), 0, 0);
    c.fill(App::W, 0, PANEL_W, SIM_H, 0x1C1C1C);
    c.fill(App::W, 0, 2, SIM_H, 0x000000);
    c.text(App::W + 22, 18, "MPC Live · simulateur", 2, 0x8A8A8A);
    for (int i = 0; i < (int)(sizeof BUTTONS / sizeof BUTTONS[0]); i++) {
        const SimButton& sb = BUTTONS[i];
        bool lit = app->buttonLit(sb.b);
        uint32_t on = sb.b == Btn::REC ? 0xE04848 : (sb.b == Btn::PLAY ? 0x5BD16A : 0xE8E8E8);
        uint32_t bg = lit ? on : (mouseButton == i ? 0x4A4A4A : 0x2E2E2E);
        c.fill(sb.r, bg);
        c.frame(sb.r, 0x444444);
        c.textCentered(sb.r, sb.label, 2, lit ? 0x111111 : 0xE8E8E8);
    }
    for (int p = 0; p < 16; p++) {
        Box r = padRect(p);
        c.fill(r, 0x0E0E0E);
        c.fill(r.x + 3, r.y + 3, r.w - 6, r.h - 6, app->padColor(p));
        c.text(r.x + 10, r.y + 10, PAD_KEYS[p], 2, 0x777777);
        c.text(r.x + r.w - 30, r.y + r.h - 22, std::to_string(p + 1), 1, 0x777777);
    }
}

- (void)drawRect:(NSRect)dirty {
    [self compose];
    CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
    CGContextRef bmp = CGBitmapContextCreate(sim->pixels(), SIM_W, SIM_H, 8, SIM_W * 4, cs,
                                             kCGBitmapByteOrder32Little | kCGImageAlphaNoneSkipFirst);
    CGImageRef img = CGBitmapContextCreateImage(bmp);
    CGContextRef ctx = [[NSGraphicsContext currentContext] CGContext];
    CGContextSetInterpolationQuality(ctx, kCGInterpolationHigh);
    // La vue est retournée (y vers le bas) : on retourne l'image pour la dessiner à l'endroit.
    CGContextSaveGState(ctx);
    CGContextTranslateCTM(ctx, 0, self.bounds.size.height);
    CGContextScaleCTM(ctx, 1, -1);
    CGContextDrawImage(ctx, NSRectToCGRect(self.bounds), img);
    CGContextRestoreGState(ctx);
    CGImageRelease(img);
    CGContextRelease(bmp);
    CGColorSpaceRelease(cs);
}

- (void)mouseDown:(NSEvent*)e {
    NSPoint p = [self simPoint:e];
    int x = (int)p.x, y = (int)p.y;
    mousePad = -1; mouseButton = -1; mouseOnScreen = NO;
    if (x < App::W) { mouseOnScreen = YES; app->touchDown(x, y); return; }
    for (int i = 0; i < 16; i++) {
        Box r = padRect(i);
        if (r.contains(x, y)) {
            // Plus on tape haut dans le pad, plus c'est fort.
            int vel = 127 - (y - r.y) * 60 / r.h;
            mousePad = i; app->padDown(i, vel); return;
        }
    }
    for (int i = 0; i < (int)(sizeof BUTTONS / sizeof BUTTONS[0]); i++)
        if (BUTTONS[i].r.contains(x, y)) { mouseButton = i; app->button(BUTTONS[i].b); return; }
}

- (void)mouseDragged:(NSEvent*)e {
    if (!mouseOnScreen) return;
    NSPoint p = [self simPoint:e];
    app->touchMove((int)p.x, (int)p.y);
}

- (void)mouseUp:(NSEvent*)e {
    NSPoint p = [self simPoint:e];
    if (mouseOnScreen) app->touchUp((int)p.x, (int)p.y);
    if (mousePad >= 0) app->padUp(mousePad);
    mousePad = -1; mouseButton = -1; mouseOnScreen = NO;
}

- (void)keyDown:(NSEvent*)e {
    if (app->textEntryOpen()) {   // fenêtre de saisie : le clavier de l'ordinateur écrit
        if (e.keyCode == 51) { app->typeChar('\b'); return; }
        if (e.keyCode == 36 || e.keyCode == 76) { app->typeChar('\n'); return; }
        if (e.keyCode == 53) { app->typeChar(27); return; }
        NSString* chars = e.characters;
        for (NSUInteger i = 0; i < chars.length; i++) app->typeChar([chars characterAtIndex:i]);
        return;
    }
    if (e.isARepeat) return;
    int pad = padForKeyCode(e.keyCode);
    if (pad >= 0) { app->padDown(pad, 110); return; }
    switch (e.keyCode) {
        case 49: app->button(engine->isPlaying() ? Btn::STOP : Btn::PLAY); break;  // espace
        case 36: app->button(Btn::REC); break;          // entrée
        case 48: app->button(Btn::VIEW); break;         // tab
        case 37: app->button(Btn::LAUNCH); break;       // L
        case 53: app->button(Btn::MENU); break;         // Échap = bouton MENU
        case 17: app->button(Btn::TAP); break;          // T = bouton TAP
        case 122: app->padBankButton(0); break;         // F1 à F4 = boutons Pad Bank A à D
        case 120: app->padBankButton(1); break;
        case 99: app->padBankButton(2); break;
        case 118: app->padBankButton(3); break;
        case 27: app->button(Btn::MINUS); break;        // touche - = bouton -
        case 24: app->button(Btn::PLUS); break;         // touche = = bouton +
        case 40: app->wheelPush(true); break;           // K = appui sur la molette
        case 46:                                        // M = bouton MAIN (Maj+M : TRACK)
            app->setShift((e.modifierFlags & NSEventModifierFlagShift) != 0);
            app->button(Btn::MAIN);
            app->setShift(false);
            break;
        // F5 PLAY START, F6 OVERDUB, F7 NOTE REPEAT (Maj : LATCH), F8 FULL LEVEL (Maj : HALF), F9 16 LEVELS, F10 ERASE
        case 96: app->button(Btn::PLAY_START); break;
        case 97: app->button(Btn::OVERDUB); break;
        case 98: case 100: case 101: case 109: {
            if (e.isARepeat) break;
            Btn b = e.keyCode == 98 ? Btn::NOTE_REPEAT : e.keyCode == 100 ? Btn::FULL_LEVEL : e.keyCode == 101 ? Btn::LEVELS16 : Btn::ERASE;
            app->setShift((e.modifierFlags & NSEventModifierFlagShift) != 0);
            app->button(b);
            app->setShift(false);
            break;
        }
        case 35:                                        // P = COPY, Maj+P = DELETE (SHIFT + COPY)
            app->setShift((e.modifierFlags & NSEventModifierFlagShift) != 0);
            app->button(Btn::COPY);
            app->setShift(false);
            break;
        case 32:                                        // U = UNDO, Maj+U = REDO (SHIFT + UNDO)
            app->setShift((e.modifierFlags & NSEventModifierFlagShift) != 0);
            app->button(Btn::UNDO);
            app->setShift(false);
            break;
        case 123: app->button(Btn::TRACK_PREV); break;
        case 124: app->button(Btn::TRACK_NEXT); break;
        case 126: app->button(Btn::SCENE_PREV); break;
        case 125: app->button(Btn::SCENE_NEXT); break;
        default: break;
    }
}

- (void)keyUp:(NSEvent*)e {
    int pad = padForKeyCode(e.keyCode);
    if (pad >= 0) app->padUp(pad);
    if (e.keyCode == 40) app->wheelPush(false);
    if (e.keyCode == 98) app->buttonUp(Btn::NOTE_REPEAT);
    if (e.keyCode == 109) app->buttonUp(Btn::ERASE);
    if (e.keyCode == 27) app->buttonUp(Btn::MINUS);
    if (e.keyCode == 24) app->buttonUp(Btn::PLUS);
}

// Molette de la souris = grosse molette de la MPC (un cran par geste).
- (void)scrollWheel:(NSEvent*)e {
    static double acc = 0;
    acc += e.scrollingDeltaY * (e.hasPreciseScrollingDeltas ? 0.05 : 1.0);
    while (acc >= 1) { app->wheel(-1); acc -= 1; }
    while (acc <= -1) { app->wheel(1); acc += 1; }
}

@end

@interface AppDelegate : NSObject <NSApplicationDelegate> {
    Engine* engine;
    App* app;
    NSWindow* window;
    SimView* view;
    AudioComponentInstance unit;
    CFTimeInterval last;
    MIDIClientRef midiClient;
    MIDIPortRef midiPort;
    MIDIEndpointRef midiVirtual;
    std::vector<MIDIEndpointRef> midiSources;
    MIDIPortRef midiOutPort;
}
@end

// Sorties MIDI : index du port (comme pour l'application) → destination CoreMIDI.
static std::mutex gDestMtx;
static std::vector<MIDIEndpointRef> gDests;
static std::atomic<bool> gSendRunning{false};

static void sendMidi(MIDIPortRef port, int idx, const uint8_t* b, int len) {
    std::lock_guard<std::mutex> lk(gDestMtx);
    if (idx < 0 || idx >= (int)gDests.size() || !gDests[idx]) return;
    MIDIEventList list;
    MIDIEventPacket* p = MIDIEventListInit(&list, kMIDIProtocol_1_0);
    uint32_t w = 0x20000000u | ((uint32_t)b[0] << 16) | ((uint32_t)b[1] << 8) | (len > 2 ? b[2] : 0);
    MIDIEventListAdd(&list, sizeof list, p, 0, 1, &w);
    MIDISendEventList(port, gDests[idx], &list);
}

@implementation AppDelegate

- (void)applicationDidFinishLaunching:(NSNotification*)n {
    engine = new Engine();
    engine->setSampleRate(48000.f);
    NSString* dir = [NSHomeDirectory() stringByAppendingPathComponent:@"Music/MPCSeq"];
    app = new App(*engine, std::string(dir.UTF8String));

    NSRect frame = NSMakeRect(0, 0, SIM_W * 0.7, SIM_H * 0.7);
    window = [[NSWindow alloc] initWithContentRect:frame
                                         styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                                                   NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable
                                           backing:NSBackingStoreBuffered defer:NO];
    window.title = @"JossLink — simulateur";
    window.contentAspectRatio = NSMakeSize(SIM_W, SIM_H);
    view = [[SimView alloc] initWithFrame:frame];
    view->engine = engine;
    view->app = app;
    view->sim.reset(new Canvas(SIM_W, SIM_H));
    view->mousePad = -1;
    view->mouseButton = -1;
    window.contentView = view;
    [window center];
    [window makeKeyAndOrderFront:nil];
    [window makeFirstResponder:view];

    [self startAudio];
    [self startInput];
    [self startMidi];

    last = CACurrentMediaTime();
    NSTimer* timer = [NSTimer timerWithTimeInterval:1.0 / 60.0 target:self selector:@selector(tick:)
                                           userInfo:nil repeats:YES];
    [[NSRunLoop mainRunLoop] addTimer:timer forMode:NSRunLoopCommonModes];
    [NSApp activateIgnoringOtherApps:YES];
}

- (void)startAudio {
    AudioComponentDescription d = {kAudioUnitType_Output, kAudioUnitSubType_DefaultOutput,
                                   kAudioUnitManufacturer_Apple, 0, 0};
    AudioComponent comp = AudioComponentFindNext(NULL, &d);
    if (!comp || AudioComponentInstanceNew(comp, &unit) != noErr) { NSLog(@"Pas de sortie audio"); return; }
    AudioStreamBasicDescription f = {};
    f.mSampleRate = 48000; f.mFormatID = kAudioFormatLinearPCM;
    f.mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked;
    f.mChannelsPerFrame = 2; f.mBitsPerChannel = 32;
    f.mBytesPerFrame = 8; f.mFramesPerPacket = 1; f.mBytesPerPacket = 8;
    AudioUnitSetProperty(unit, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 0, &f, sizeof f);
    AURenderCallbackStruct cb = {renderCallback, engine};
    AudioUnitSetProperty(unit, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input, 0, &cb, sizeof cb);
    AudioUnitInitialize(unit);
    AudioOutputUnitStart(unit);
}

- (void)startInput {
    AudioDeviceID dev = 0;
    UInt32 size = sizeof dev;
    AudioObjectPropertyAddress addr = {kAudioHardwarePropertyDefaultInputDevice, kAudioObjectPropertyScopeGlobal,
                                       kAudioObjectPropertyElementMain};
    if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &addr, 0, NULL, &size, &dev) != noErr || dev == 0) {
        NSLog(@"Pas d'entrée audio"); return;
    }
    AudioComponentDescription d = {kAudioUnitType_Output, kAudioUnitSubType_HALOutput, kAudioUnitManufacturer_Apple, 0, 0};
    AudioComponent comp = AudioComponentFindNext(NULL, &d);
    if (!comp || AudioComponentInstanceNew(comp, &gInput.unit) != noErr) return;
    UInt32 one = 1, zero = 0;
    AudioUnitSetProperty(gInput.unit, kAudioOutputUnitProperty_EnableIO, kAudioUnitScope_Input, 1, &one, sizeof one);
    AudioUnitSetProperty(gInput.unit, kAudioOutputUnitProperty_EnableIO, kAudioUnitScope_Output, 0, &zero, sizeof zero);
    AudioUnitSetProperty(gInput.unit, kAudioOutputUnitProperty_CurrentDevice, kAudioUnitScope_Global, 0, &dev, sizeof dev);
    AudioStreamBasicDescription devFmt = {};
    size = sizeof devFmt;
    AudioUnitGetProperty(gInput.unit, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 1, &devFmt, &size);
    gInput.rate = devFmt.mSampleRate > 0 ? devFmt.mSampleRate : 48000;
    gInput.channels = devFmt.mChannelsPerFrame >= 2 ? 2 : 1;
    gInput.engine = engine;
    AudioStreamBasicDescription f = {};
    f.mSampleRate = gInput.rate; f.mFormatID = kAudioFormatLinearPCM;
    f.mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked;
    f.mChannelsPerFrame = gInput.channels; f.mBitsPerChannel = 32;
    f.mBytesPerFrame = 4 * gInput.channels; f.mFramesPerPacket = 1; f.mBytesPerPacket = f.mBytesPerFrame;
    AudioUnitSetProperty(gInput.unit, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Output, 1, &f, sizeof f);
    AURenderCallbackStruct cb = {inputCallback, NULL};
    AudioUnitSetProperty(gInput.unit, kAudioOutputUnitProperty_SetInputCallback, kAudioUnitScope_Global, 0, &cb, sizeof cb);
    if (AudioUnitInitialize(gInput.unit) != noErr || AudioOutputUnitStart(gInput.unit) != noErr)
        NSLog(@"Entrée audio indisponible");
}

// Écoute toutes les sources MIDI (USB, interfaces DIN, réseau, IAC) + une entrée virtuelle « MPCSeq ».
- (void)startMidi {
    __weak AppDelegate* weakSelf = self;
    if (MIDIClientCreateWithBlock(CFSTR("JossLink"), &midiClient, ^(const MIDINotification* n) {
            if (n->messageID == kMIDIMsgSetupChanged)
                dispatch_async(dispatch_get_main_queue(), ^{ [weakSelf connectMidi]; });
        }) != noErr) { NSLog(@"MIDI indisponible"); return; }
    App* a = app;
    MIDIInputPortCreateWithProtocol(midiClient, CFSTR("Entrée"), kMIDIProtocol_1_0, &midiPort,
        ^(const MIDIEventList* list, void* ref) {
            std::vector<uint8_t> bytes = umpToBytes(list);
            int port = (int)(intptr_t)ref;
            if (bytes.empty()) return;
            dispatch_async(dispatch_get_main_queue(), ^{ a->midiIn(port, bytes.data(), (int)bytes.size()); });
        });
    MIDIDestinationCreateWithProtocol(midiClient, CFSTR("JossLink"), kMIDIProtocol_1_0, &midiVirtual,
        ^(const MIDIEventList* list, void*) {
            std::vector<uint8_t> bytes = umpToBytes(list);
            if (bytes.empty()) return;
            dispatch_async(dispatch_get_main_queue(), ^{ a->midiIn(0, bytes.data(), (int)bytes.size()); });
        });
    MIDIOutputPortCreate(midiClient, CFSTR("Sortie"), &midiOutPort);
    [self connectMidi];
    // Envoi des notes des pistes vers leurs appareils, toutes les millisecondes.
    Engine* e = engine;
    MIDIPortRef outPort = midiOutPort;
    gSendRunning = true;
    std::thread([e, outPort]() {
        CFTimeInterval t0 = CACurrentMediaTime();
        while (gSendRunning) {
            e->pumpMidiOut((CACurrentMediaTime() - t0) * 1000.0,
                           [&](int port, const uint8_t* b, int len) { sendMidi(outPort, port, b, len); });
            usleep(1000);
        }
    }).detach();
}

- (void)connectMidi {
    for (MIDIEndpointRef s : midiSources) MIDIPortDisconnectSource(midiPort, s);
    midiSources.clear();
    auto nameOf = [](MIDIEndpointRef ep, const char* dflt) {
        CFStringRef name = NULL;
        MIDIObjectGetStringProperty(ep, kMIDIPropertyDisplayName, &name);
        std::string s = name ? std::string([(__bridge NSString*)name UTF8String]) : dflt;
        if (name) CFRelease(name);
        return s;
    };
    // Une ligne par appareil : son entrée et / ou sa sortie, réunies par le nom.
    std::vector<App::MidiPortInfo> ports = {{"JossLink (entrée virtuelle)", true, false}};
    std::vector<MIDIEndpointRef> dests = {0};
    ItemCount n = MIDIGetNumberOfSources();
    for (ItemCount i = 0; i < n; i++) {
        MIDIEndpointRef src = MIDIGetSource(i);
        ports.push_back({nameOf(src, "Source MIDI"), true, false});
        dests.push_back(0);
        MIDIPortConnectSource(midiPort, src, (void*)(intptr_t)(ports.size() - 1));
        midiSources.push_back(src);
    }
    ItemCount nd = MIDIGetNumberOfDestinations();
    for (ItemCount i = 0; i < nd; i++) {
        MIDIEndpointRef dst = MIDIGetDestination(i);
        if (dst == midiVirtual) continue;
        std::string nm = nameOf(dst, "Destination MIDI");
        size_t k = 1;
        while (k < ports.size() && !(ports[k].name == nm && !ports[k].out)) k++;
        if (k == ports.size()) { ports.push_back({nm, false, true}); dests.push_back(dst); }
        else { ports[k].out = true; dests[k] = dst; }
    }
    {
        std::lock_guard<std::mutex> lk(gDestMtx);
        gDests = dests;
    }
    app->setMidiPorts(ports);
}

- (void)tick:(NSTimer*)t {
    CFTimeInterval now = CACurrentMediaTime();
    app->update((float)(now - last));
    last = now;
    [view setNeedsDisplay:YES];
}

- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication*)s { return YES; }

- (void)applicationWillTerminate:(NSNotification*)n {
    if (app) app->saveNow();
    gSendRunning = false;
    usleep(3000);
    if (unit) { AudioOutputUnitStop(unit); AudioComponentInstanceDispose(unit); }
    if (gInput.unit) { AudioOutputUnitStop(gInput.unit); AudioComponentInstanceDispose(gInput.unit); }
}

@end

int main() {
    @autoreleasepool {
        NSApplication* a = [NSApplication sharedApplication];
        [a setActivationPolicy:NSApplicationActivationPolicyRegular];
        AppDelegate* d = [AppDelegate new];
        a.delegate = d;
        // Menu minimal pour Cmd+Q.
        NSMenu* bar = [NSMenu new];
        NSMenuItem* item = [NSMenuItem new];
        [bar addItem:item];
        NSMenu* m = [NSMenu new];
        [m addItemWithTitle:@"Quitter JossLink" action:@selector(terminate:) keyEquivalent:@"q"];
        item.submenu = m;
        a.mainMenu = bar;
        [a run];
    }
    return 0;
}
