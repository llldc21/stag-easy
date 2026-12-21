#import <Cocoa/Cocoa.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#import <WebKit/WebKit.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

#include "AppCore.h"
#include "UiServer.h"

namespace {

NSString* const kBridgeName = @"stag";

NSDictionary* statusDictionary(const AppCore::Status& status) {
  NSMutableArray* layers = [NSMutableArray array];
  for (const LayerStatus& layer : status.layers) {
    [layers addObject:@{
      @"id" : [NSString stringWithUTF8String:layer.id.c_str()],
      @"name" : [NSString stringWithUTF8String:layer.name.c_str()],
      @"engine" : [NSString stringWithUTF8String:layer.engine.c_str()],
      @"source" : [NSString stringWithUTF8String:layer.source.c_str()],
      @"color" : [NSString stringWithUTF8String:layer.color.c_str()],
      @"enabled" : @(layer.enabled),
      @"mute" : @(layer.mute),
      @"solo" : @(layer.solo),
      @"volume" : @(layer.volume),
      @"pan" : @(layer.pan),
      @"cutoff" : @(layer.cutoff),
      @"reverb" : @(layer.reverb),
      @"attack" : @(layer.attack),
      @"velocity" : @(layer.velocity),
      @"release" : @(layer.release),
      @"noteLow" : @(layer.noteLow),
      @"noteHigh" : @(layer.noteHigh),
      @"velLow" : @(layer.velLow),
      @"velHigh" : @(layer.velHigh),
      @"transpose" : @(layer.transpose),
      @"midiChannel" : @(layer.midiChannel),
      @"reverbAuId" : [NSString stringWithUTF8String:layer.reverbAuId.c_str()],
      @"reverbAuName" : [NSString stringWithUTF8String:layer.reverbAuName.c_str()],
      @"reverbAuBypassed" : @(layer.reverbAuBypassed),
    }];
  }
  NSMutableArray* plugins = [NSMutableArray array];
  for (const stag::PluginState& plugin : status.plugins) {
    NSMutableArray* params = [NSMutableArray array];
    for (float value : plugin.params) {
      [params addObject:@(value)];
    }
    [plugins addObject:@{
      @"id" : [NSString stringWithUTF8String:plugin.id.c_str()],
      @"on" : @(plugin.enabled),
      @"params" : params,
    }];
  }
  NSMutableArray* auSlots = [NSMutableArray array];
  for (const AppCore::AuStatus& slot : status.auSlots) {
    [auSlots addObject:@{
      @"id" : [NSString stringWithUTF8String:slot.id.c_str()],
      @"name" : [NSString stringWithUTF8String:slot.name.c_str()],
      @"bypassed" : @(slot.bypassed),
    }];
  }
  NSMutableArray* drumPads = [NSMutableArray array];
  for (const AppCore::PadStatus& pad : status.drumPads) {
    [drumPads addObject:@{
      @"note" : @(pad.note),
      @"name" : [NSString stringWithUTF8String:pad.name.c_str()],
      @"path" : [NSString stringWithUTF8String:pad.path.c_str()],
      @"loaded" : @(pad.loaded),
    }];
  }
  return @{
    @"type" : @"status",
    @"latency" : [NSString stringWithFormat:@"%.1f ms", status.latencyMs],
    @"buffer" : [NSString stringWithFormat:@"%d samples", status.bufferSize],
    @"sampleRate" : [NSString stringWithFormat:@"%.0f Hz", status.sampleRate],
    @"midi" : status.midiSources > 0
        ? [NSString stringWithUTF8String:status.midiNames.c_str()]
        : @"nenhum dispositivo",
    @"timbre" : [NSString stringWithUTF8String:status.timbre.c_str()],
    @"preset" : [NSString stringWithUTF8String:status.preset.c_str()],
    @"presetId" : [NSString stringWithUTF8String:status.presetId.c_str()],
    @"engine" : [NSString stringWithUTF8String:status.engine.c_str()],
    @"xruns" : @(status.xruns),
    @"peak" : @(status.peak),
    @"recording" : @(status.recording),
    @"recorded" : @(status.recorded),
    @"lastRecording" : [NSString stringWithUTF8String:status.lastRecording.c_str()],
    @"layersRevision" : @(status.layersRevision),
    @"layers" : layers,
    @"plugins" : plugins,
    @"drumPads" : drumPads,
    @"continuousTimbre" : [NSString stringWithUTF8String:status.continuousTimbre.c_str()],
    @"auSlots" : auSlots,
    @"auRevision" : @(status.auRevision),
    @"drumVolume" : @(status.drumVolume),
    @"continuousVolume" : @(status.continuousVolume),
    @"masterVolume" : @(status.masterVolume),
    @"lowCut" : @(status.lowCut),
    @"dirty" : @(status.dirty),
  };
}

NSDictionary* setlistDictionary(const AppCore::SetlistSnapshot& snapshot) {
  NSMutableArray* entries = [NSMutableArray array];
  for (const stag::SetlistEntry& entry : snapshot.setlist.entries) {
    NSMutableArray* scenes = [NSMutableArray array];
    for (const stag::SetlistScene& scene : entry.scenes) {
      NSMutableArray* chart = [NSMutableArray array];
      for (const std::string& line : scene.chart) {
        [chart addObject:[NSString stringWithUTF8String:line.c_str()]];
      }
      [scenes addObject:@{
        @"label" : [NSString stringWithUTF8String:scene.label.c_str()],
        @"chart" : chart,
      }];
    }
    [entries addObject:@{
      @"presetId" : [NSString stringWithUTF8String:entry.presetId.c_str()],
      @"name" : [NSString stringWithUTF8String:entry.name.c_str()],
      @"scene" : [NSString stringWithUTF8String:entry.scene.c_str()],
      @"key" : [NSString stringWithUTF8String:entry.key.c_str()],
      @"capo" : @(entry.capo),
      @"writtenKey" : [NSString stringWithUTF8String:entry.writtenKey.c_str()],
      @"scenes" : scenes,
    }];
  }
  return @{
    @"type" : @"setlist",
    @"index" : @(snapshot.index),
    @"revision" : @(snapshot.revision),
    @"readOnly" : @(snapshot.readOnly),
    @"message" : [NSString stringWithUTF8String:snapshot.message.c_str()],
    @"id" : [NSString stringWithUTF8String:snapshot.setlist.id.c_str()],
    @"name" : [NSString stringWithUTF8String:snapshot.setlist.name.c_str()],
    @"entries" : entries,
  };
}

} // namespace

@interface AppDelegate : NSObject <NSApplicationDelegate, WKScriptMessageHandler, WKNavigationDelegate>
@end

@interface AppDelegate ()
- (void)pickPluginAction:(int)layerIndex;
- (void)runSetlistMove:(AppCore::SetlistMoveResult (^)(BOOL discardChanges))move;
@end

@implementation AppDelegate {
  AppCore _core;
  UiServer _uiServer;
  NSWindow* _window;
  WKWebView* _webView;
  NSTimer* _statusTimer;
  NSTimer* _levelTimer;
  BOOL _started;
}

- (void)applicationDidFinishLaunching:(NSNotification*)notification {
  (void)notification;
  [self buildMenu];
  [self buildWindow];

  std::string error;
  _started = _core.start(256, error);
  if (!_started) {
    [self showError:[NSString stringWithFormat:@"Falha ao iniciar o áudio: %s", error.c_str()]];
  } else {
    _statusTimer = [NSTimer scheduledTimerWithTimeInterval:0.15
                                                   target:self
                                                 selector:@selector(pushStatus)
                                                 userInfo:nil
                                                  repeats:YES];
    _levelTimer = [NSTimer scheduledTimerWithTimeInterval:0.05
                                                  target:self
                                                selector:@selector(pushLevels)
                                                userInfo:nil
                                                 repeats:YES];
  }
  [NSApp activateIgnoringOtherApps:YES];
}

- (void)applicationWillTerminate:(NSNotification*)notification {
  (void)notification;
  if (_started) {
    // Stop the audio first: the AU state snapshot in savePreset must not race
    // with the render thread.
    _core.stop();
    _core.saveSettings();
    std::string error;
    _core.savePreset(error);
  }
}

- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication*)sender {
  (void)sender;
  return YES;
}

- (void)buildMenu {
  NSMenu* mainMenu = [[NSMenu alloc] init];
  NSMenuItem* appItem = [[NSMenuItem alloc] init];
  [mainMenu addItem:appItem];
  NSMenu* appMenu = [[NSMenu alloc] init];
  [appMenu addItemWithTitle:@"Sobre StagEasy" action:@selector(orderFrontStandardAboutPanel:) keyEquivalent:@""];
  [appMenu addItem:[NSMenuItem separatorItem]];
  NSMenuItem* loadItem = [appMenu addItemWithTitle:@"Carregar timbre…" action:@selector(loadTimbreAction:) keyEquivalent:@"o"];
  [loadItem setTarget:self];
  NSMenuItem* saveItem = [appMenu addItemWithTitle:@"Salvar preset" action:@selector(savePresetAction:) keyEquivalent:@"s"];
  [saveItem setTarget:self];
  [appMenu addItem:[NSMenuItem separatorItem]];
  [appMenu addItemWithTitle:@"Encerrar StagEasy" action:@selector(terminate:) keyEquivalent:@"q"];
  [appItem setSubmenu:appMenu];
  [NSApp setMainMenu:mainMenu];

  NSMenuItem* editItem = [[NSMenuItem alloc] init];
  [mainMenu addItem:editItem];
  NSMenu* editMenu = [[NSMenu alloc] initWithTitle:@"Editar"];
  [editMenu addItemWithTitle:@"Desfazer" action:@selector(undo:) keyEquivalent:@"z"];
  [editMenu addItemWithTitle:@"Refazer" action:@selector(redo:) keyEquivalent:@"Z"];
  [editMenu addItem:[NSMenuItem separatorItem]];
  [editMenu addItemWithTitle:@"Copiar" action:@selector(copy:) keyEquivalent:@"c"];
  [editMenu addItemWithTitle:@"Colar" action:@selector(paste:) keyEquivalent:@"v"];
  [editMenu addItemWithTitle:@"Selecionar tudo" action:@selector(selectAll:) keyEquivalent:@"a"];
  [editItem setSubmenu:editMenu];
}

- (void)buildWindow {
  NSRect frame = NSMakeRect(0, 0, 1512, 900);
  _window = [[NSWindow alloc]
      initWithContentRect:frame
                styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                          NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable
                  backing:NSBackingStoreBuffered
                    defer:NO];
  [_window setTitle:@"StagEasy"];
  [_window center];

  WKWebViewConfiguration* config = [[WKWebViewConfiguration alloc] init];
  WKUserContentController* controller = [[WKUserContentController alloc] init];
  [controller addScriptMessageHandler:self name:kBridgeName];
  NSString* errorHook =
      @"window.addEventListener('error',function(e){try{window.webkit.messageHandlers.stag."
      @"postMessage({cmd:'log',message:String(e.message)+' @ '+(e.filename||'')+':'+"
      @"(e.lineno||0)})}catch(_){}});"
      @"window.addEventListener('unhandledrejection',function(e){try{window.webkit."
      @"messageHandlers.stag.postMessage({cmd:'log',message:'promise: '+String(e.reason)})}"
      @"catch(_){}});";
  [controller addUserScript:[[WKUserScript alloc] initWithSource:errorHook
                                                 injectionTime:WKUserScriptInjectionTimeAtDocumentStart
                                              forMainFrameOnly:YES]];
  [config setUserContentController:controller];

  _webView = [[WKWebView alloc] initWithFrame:frame configuration:config];
  [_webView setAutoresizingMask:NSViewWidthSizable | NSViewHeightSizable];
  [_webView setNavigationDelegate:self];
  [_window setContentView:_webView];

  NSBundle* bundle = [NSBundle mainBundle];
  NSString* index = [bundle pathForResource:@"index" ofType:@"html" inDirectory:@"ui"];
  std::string serverError;
  if (index != nil &&
      _uiServer.start(std::filesystem::path(index.UTF8String).parent_path(), serverError)) {
    std::fprintf(stderr, "ui server: %s\n", _uiServer.url().c_str());
    NSString* address = [NSString stringWithFormat:@"%s#/rack", _uiServer.url().c_str()];
    NSURL* url = [NSURL URLWithString:address];
    [_webView loadRequest:[NSURLRequest requestWithURL:url]];
  } else {
    std::fprintf(stderr, "ui server failed: %s\n", serverError.c_str());
    NSString* fallbackHtml =
        @"<body style='background:#0b0d10;color:#eee;font-family:sans-serif'>"
         "<p>UI não encontrada no bundle.</p></body>";
    [_webView loadHTMLString:fallbackHtml baseURL:nil];
  }
  [_window makeKeyAndOrderFront:nil];
}

- (void)showError:(NSString*)message {
  NSAlert* alert = [[NSAlert alloc] init];
  [alert setMessageText:@"StagEasy"];
  [alert setInformativeText:message];
  [alert addButtonWithTitle:@"OK"];
  [alert runModal];
}

- (void)pickPluginAction:(int)layerIndex {
  const std::vector<stag::AuHost::Info> effects = stag::AuHost::listEffects();
  if (effects.empty()) {
    [self showError:@"Nenhum plugin AU de efeito encontrado nesta máquina."];
    return;
  }
  NSAlert* alert = [[NSAlert alloc] init];
  alert.messageText = layerIndex >= 0 ? @"Inserir reverb AU na camada" : @"Inserir plugin AU";
  alert.informativeText = layerIndex >= 0
      ? [NSString stringWithFormat:@"O efeito processa só a camada %d; o knob Reverb vira wet mix.",
                                   layerIndex + 1]
      : @"O efeito entra no master, antes dos efeitos internos.";
  [alert addButtonWithTitle:@"Inserir"];
  [alert addButtonWithTitle:@"Cancelar"];
  NSPopUpButton* popup = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(0, 0, 380, 26)
                                                  pullsDown:NO];
  for (const stag::AuHost::Info& effect : effects) {
    NSString* name = [NSString stringWithUTF8String:effect.name.c_str()];
    NSString* maker = [NSString stringWithUTF8String:effect.manufacturer.c_str()];
    NSString* title = maker.length > 0
        ? [NSString stringWithFormat:@"%@ · %@", name, maker]
        : name;
    [popup addItemWithTitle:title];
    popup.lastItem.representedObject = [NSString stringWithUTF8String:effect.id.c_str()];
  }
  alert.accessoryView = popup;
  if ([alert runModal] != NSAlertFirstButtonReturn) {
    return;
  }
  NSString* selected = popup.selectedItem.representedObject;
  if (selected == nil) {
    return;
  }
  std::string error;
  const bool added = layerIndex >= 0
      ? _core.addLayerReverbAu(layerIndex, selected.UTF8String, error)
      : _core.addAu(selected.UTF8String, error);
  if (!added) {
    [self showError:[NSString stringWithFormat:@"Falha ao carregar o AU: %s", error.c_str()]];
  }
  [self pushStatus];
}

- (void)evaluate:(NSDictionary*)payload function:(NSString*)function {
  if (_webView == nil) {
    return;
  }
  NSError* error = nil;
  NSData* data = [NSJSONSerialization dataWithJSONObject:payload options:0 error:&error];
  if (data == nil) {
    return;
  }
  NSString* json = [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding];
  NSString* script =
      [NSString stringWithFormat:@"window.%@ && window.%@(%@);", function, function, json];
  [_webView evaluateJavaScript:script completionHandler:nil];
}

- (void)pushSetlist {
  [self evaluate:setlistDictionary(_core.setlistSnapshot()) function:@"stagEasySetlist"];
}

- (void)pushStatus {
  if (!_started || _webView == nil) {
    return;
  }
  std::string finished;
  std::string recordError;
  if (_core.takeFinishedRecording(finished, recordError)) {
    if (!recordError.empty()) {
      [self showError:[NSString stringWithFormat:@"Não consegui salvar a gravação: %s",
                                                 recordError.c_str()]];
    }
  }
  NSDictionary* status = statusDictionary(_core.status());
  NSError* error = nil;
  NSData* data = [NSJSONSerialization dataWithJSONObject:status options:0 error:&error];
  if (data == nil) {
    return;
  }
  NSString* json = [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding];
  NSString* script = [NSString
      stringWithFormat:@"window.stagEasyEvent && window.stagEasyEvent(%@);", json];
  [_webView evaluateJavaScript:script completionHandler:nil];
}

- (void)pushLevels {
  if (!_started || _webView == nil) {
    return;
  }
  const AppCore::Levels levels = _core.levels();
  NSMutableArray* layers = [NSMutableArray arrayWithCapacity:levels.layers.size()];
  for (float level : levels.layers) {
    [layers addObject:@(level)];
  }
  NSDictionary* payload = @{@"peak" : @(levels.peak), @"layers" : layers};
  NSError* error = nil;
  NSData* data = [NSJSONSerialization dataWithJSONObject:payload options:0 error:&error];
  if (data == nil) {
    return;
  }
  NSString* json = [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding];
  NSString* script = [NSString
      stringWithFormat:@"window.stagEasyLevels && window.stagEasyLevels(%@);", json];
  [_webView evaluateJavaScript:script completionHandler:nil];
}

- (void)openTimbrePanel:(void (^)(NSString* path))handler {
  NSOpenPanel* panel = [NSOpenPanel openPanel];
  [panel setAllowsMultipleSelection:NO];
  [panel setCanChooseDirectories:NO];
  NSMutableArray<UTType*>* types = [NSMutableArray array];
  for (NSString* ext in @[ @"sf2", @"wav" ]) {
    UTType* type = [UTType typeWithFilenameExtension:ext];
    if (type != nil) {
      [types addObject:type];
    }
  }
  [panel setAllowedContentTypes:types];
  [panel beginSheetModalForWindow:_window
               completionHandler:^(NSModalResponse response) {
                 if (response != NSModalResponseOK || panel.URL == nil) {
                   return;
                 }
                 handler(panel.URL.path);
               }];
}

- (void)loadTimbreForLayer:(int)layerIndex {
  if (!_started) {
    return;
  }
  [self openTimbrePanel:^(NSString* path) {
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
      std::string error;
      const bool ok = self->_core.loadTimbre(layerIndex, path.UTF8String, error);
      dispatch_async(dispatch_get_main_queue(), ^{
        if (!ok) {
          [self showError:[NSString stringWithFormat:@"%s", error.c_str()]];
        }
        [self pushStatus];
      });
    });
  }];
}

- (void)loadPadTimbreAction:(id)target {
  if (!_started) {
    return;
  }
  const bool continuous =
      [target isKindOfClass:[NSString class]] && [target isEqualToString:@"continuous"];
  int note = -1;
  if (!continuous) {
    const int value = [target intValue];
    note = value >= 0 && value < stag::kDrumPadCount
        ? stag::kDrumPadNotes[static_cast<std::size_t>(value)]
        : value;
    if (stag::drumPadIndex(note) < 0) {
      return;
    }
  }
  [self openTimbrePanel:^(NSString* path) {
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
      std::string error;
      const bool ok = continuous
          ? self->_core.loadContinuousTimbre(path.UTF8String, error)
          : self->_core.loadDrumPadTimbre(note, path.UTF8String, error);
      dispatch_async(dispatch_get_main_queue(), ^{
        if (!ok) {
          [self showError:[NSString stringWithFormat:@"%s", error.c_str()]];
        }
        [self pushStatus];
      });
    });
  }];
}

- (void)removePadTimbreAction:(int)note {
  if (!_started) {
    return;
  }
  dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
    std::string error;
    const bool ok = self->_core.removeDrumPadTimbre(note, error);
    dispatch_async(dispatch_get_main_queue(), ^{
      if (!ok) {
        [self showError:[NSString stringWithFormat:@"%s", error.c_str()]];
      }
      [self pushStatus];
    });
  });
}

- (void)loadTimbreAction:(id)sender {
  (void)sender;
  [self loadTimbreForLayer:0];
}

- (void)savePresetAction:(id)sender {
  (void)sender;
  if (!_started) {
    return;
  }
  std::string error;
  if (!_core.saveActivePreset(error)) {
    [self showError:[NSString stringWithFormat:@"Não consegui salvar: %s", error.c_str()]];
  }
  [self pushSetlist];
  [self pushStatus];
}

- (void)runSetlistMove:(AppCore::SetlistMoveResult (^)(BOOL discardChanges))move {
  AppCore::SetlistMoveResult result = move(NO);
  if (result.state == AppCore::SetlistMove::NeedsDecision) {
    NSAlert* alert = [[NSAlert alloc] init];
    alert.messageText = @"Alterações não salvas";
    alert.informativeText = @"Salvar o preset atual antes de trocar de música?";
    [alert addButtonWithTitle:@"Salvar"];
    [alert addButtonWithTitle:@"Descartar"];
    [alert addButtonWithTitle:@"Cancelar"];
    const NSModalResponse answer = [alert runModal];
    if (answer == NSAlertFirstButtonReturn) {
      std::string error;
      if (!_core.saveActivePreset(error)) {
        [self showError:[NSString stringWithFormat:@"Não consegui salvar: %s",
                                                   error.c_str()]];
        return;
      }
      [self pushSetlist];
      [self pushStatus];
      result = move(YES);
    } else if (answer == NSAlertSecondButtonReturn) {
      result = move(YES);
    } else {
      return;
    }
  }
  if (result.state == AppCore::SetlistMove::Applied ||
      result.state == AppCore::SetlistMove::Unchanged ||
      result.state == AppCore::SetlistMove::Failed) {
    [self pushSetlist];
    [self pushStatus];
  }
}

- (void)noteOn:(int)note velocity:(int)velocity drum:(BOOL)drum continuous:(BOOL)continuous {
  _core.uiNoteOn(note, velocity, drum == YES, continuous == YES);
  if (drum) {
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 140 * NSEC_PER_MSEC),
                   dispatch_get_main_queue(), ^{
                     self->_core.uiNoteOff(note, true, false);
                   });
  }
}

// WKScriptMessageHandler

- (void)webView:(WKWebView*)webView didFailNavigation:(WKNavigation*)navigation withError:(NSError*)error {
  (void)webView;
  (void)navigation;
  std::fprintf(stderr, "ui navigation failed: %s\n", error.localizedDescription.UTF8String);
}

// WKScriptMessageHandler

- (void)userContentController:(WKUserContentController*)controller
      didReceiveScriptMessage:(WKScriptMessage*)message {
  (void)controller;
  if (![message.body isKindOfClass:[NSDictionary class]]) {
    return;
  }
  NSDictionary* body = (NSDictionary*)message.body;
  NSString* command = body[@"cmd"];
  if ([command isEqualToString:@"log"]) {
    std::fprintf(stderr, "ui: %s\n", [body[@"message"] description].UTF8String);
    return;
  }
  if (!_started) {
    return;
  }
  if ([command isEqualToString:@"noteOn"]) {
    [self noteOn:[body[@"note"] intValue]
        velocity:[body[@"velocity"] intValue]
            drum:[body[@"drum"] boolValue]
      continuous:[body[@"continuous"] boolValue]];
  } else if ([command isEqualToString:@"noteOff"]) {
    _core.uiNoteOff([body[@"note"] intValue], [body[@"drum"] boolValue],
                    [body[@"continuous"] boolValue]);
  } else if ([command isEqualToString:@"master"]) {
    _core.uiMasterVolume([body[@"value"] floatValue] / 100.0f);
  } else if ([command isEqualToString:@"padVolume"]) {
    _core.uiPadVolume([body[@"drum"] boolValue], [body[@"value"] floatValue] / 100.0f);
  } else if ([command isEqualToString:@"lowCut"]) {
    _core.uiLowCut([body[@"value"] floatValue] / 100.0f);
  } else if ([command isEqualToString:@"panic"]) {
    _core.uiPanic();
  } else if ([command isEqualToString:@"layerParam"]) {
    NSString* paramName = body[@"param"];
    LayerParam param;
    if ([paramName isKindOfClass:[NSString class]] &&
        parseLayerParam(paramName.UTF8String, param)) {
      _core.uiLayerParam([body[@"layer"] intValue], param, [body[@"value"] floatValue]);
    }
  } else if ([command isEqualToString:@"plugins"]) {
    NSArray* items = body[@"plugins"];
    if ([items isKindOfClass:[NSArray class]]) {
      std::vector<stag::PluginState> plugins;
      for (NSDictionary* item in items) {
        if (![item isKindOfClass:[NSDictionary class]]) {
          continue;
        }
        stag::PluginState plugin;
        NSString* pluginId = item[@"id"];
        if ([pluginId isKindOfClass:[NSString class]]) {
          plugin.id = pluginId.UTF8String;
        }
        plugin.enabled = [item[@"on"] boolValue];
        NSArray* params = item[@"params"];
        if ([params isKindOfClass:[NSArray class]]) {
          for (NSNumber* value in params) {
            plugin.params.push_back(std::clamp([value floatValue], 0.0f, 1.0f));
          }
        }
        if (!plugin.id.empty()) {
          plugins.push_back(std::move(plugin));
        }
      }
      _core.uiPluginStates(plugins);
    }
  } else if ([command isEqualToString:@"layerAdd"]) {
    std::string error;
    if (!_core.addLayer(error)) {
      [self showError:[NSString stringWithFormat:@"%s", error.c_str()]];
    }
    [self pushStatus];
  } else if ([command isEqualToString:@"layerRemove"]) {
    std::string error;
    if (!_core.removeLayer([body[@"layer"] intValue], error)) {
      [self showError:[NSString stringWithFormat:@"%s", error.c_str()]];
    }
    [self pushStatus];
  } else if ([command isEqualToString:@"pickPlugin"]) {
    [self pickPluginAction:-1];
  } else if ([command isEqualToString:@"pickLayerPlugin"]) {
    [self pickPluginAction:[body[@"layer"] intValue]];
  } else if ([command isEqualToString:@"openLayerPluginUi"]) {
    _core.openLayerReverbEditor([body[@"layer"] intValue]);
  } else if ([command isEqualToString:@"setLayerPluginBypass"]) {
    _core.setLayerReverbBypassed([body[@"layer"] intValue], [body[@"value"] boolValue]);
    [self pushStatus];
  } else if ([command isEqualToString:@"removeLayerPlugin"]) {
    std::string error;
    if (!_core.removeLayerReverbAu([body[@"layer"] intValue], error)) {
      [self showError:[NSString stringWithFormat:@"%s", error.c_str()]];
    }
    [self pushStatus];
  } else if ([command isEqualToString:@"openPluginUi"]) {
    _core.openPluginEditor([body[@"index"] intValue]);
  } else if ([command isEqualToString:@"setPluginBypass"]) {
    _core.setAuBypassed([body[@"index"] intValue], [body[@"value"] boolValue]);
    [self pushStatus];
  } else if ([command isEqualToString:@"removePlugin"]) {
    std::string error;
    if (!_core.removeAu([body[@"index"] intValue], error)) {
      [self showError:[NSString stringWithFormat:@"%s", error.c_str()]];
    }
    [self pushStatus];
  } else if ([command isEqualToString:@"movePlugin"]) {
    std::string error;
    if (!_core.moveAu([body[@"index"] intValue], [body[@"delta"] intValue], error)) {
      [self showError:[NSString stringWithFormat:@"%s", error.c_str()]];
    }
    [self pushStatus];
  } else if ([command isEqualToString:@"recordStart"]) {
    _core.uiRecordStart();
  } else if ([command isEqualToString:@"recordStop"]) {
    _core.uiRecordStop();
  } else if ([command isEqualToString:@"loadTimbre"]) {
    [self loadTimbreForLayer:[body[@"layer"] intValue]];
  } else if ([command isEqualToString:@"loadPadTimbre"]) {
    [self loadPadTimbreAction:body[@"pad"]];
  } else if ([command isEqualToString:@"removePadTimbre"]) {
    [self removePadTimbreAction:[body[@"pad"] intValue]];
  } else if ([command isEqualToString:@"savePreset"]) {
    [self savePresetAction:nil];
  } else if ([command isEqualToString:@"status"]) {
    [self pushStatus];
  } else if ([command isEqualToString:@"setlist"]) {
    [self pushSetlist];
  } else if ([command isEqualToString:@"setlistNext"]) {
    [self runSetlistMove:^AppCore::SetlistMoveResult(BOOL discard) {
      return self->_core.setlistNext(discard);
    }];
  } else if ([command isEqualToString:@"setlistPrev"]) {
    [self runSetlistMove:^AppCore::SetlistMoveResult(BOOL discard) {
      return self->_core.setlistPrev(discard);
    }];
  } else if ([command isEqualToString:@"setlistGoTo"]) {
    const std::size_t index = static_cast<std::size_t>([body[@"index"] intValue]);
    [self runSetlistMove:^AppCore::SetlistMoveResult(BOOL discard) {
      return self->_core.setlistGoTo(index, discard);
    }];
  } else if ([command isEqualToString:@"previewChart"] ||
             [command isEqualToString:@"importChart"]) {
    NSString* requestId = body[@"requestId"] != nil ? body[@"requestId"] : @"";
    NSString* text = body[@"text"] != nil ? body[@"text"] : @"";
    NSString* fileName = body[@"fileName"] != nil ? body[@"fileName"] : @"";
    const bool importing = [command isEqualToString:@"importChart"];
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
      if (importing) {
        AppCore::ChartImport outcome =
            self->_core.importChart(text.UTF8String != nullptr ? text.UTF8String : "",
                                      fileName.UTF8String != nullptr ? fileName.UTF8String : "");
        NSDictionary* payload = @{
          @"type" : @"import",
          @"requestId" : requestId,
          @"ok" : @(outcome.ok),
          @"name" : [NSString stringWithUTF8String:outcome.name.c_str()],
          @"scenes" : @(outcome.scenes),
          @"line" : @(outcome.line),
          @"message" : [NSString stringWithUTF8String:outcome.message.c_str()],
        };
        dispatch_async(dispatch_get_main_queue(), ^{
          [self evaluate:payload function:@"stagEasyImportResult"];
          if (outcome.ok) {
            [self pushSetlist];
          }
        });
      } else {
        AppCore::ChartPreview preview =
            self->_core.previewChart(text.UTF8String != nullptr ? text.UTF8String : "",
                                        fileName.UTF8String != nullptr ? fileName.UTF8String : "");
        NSMutableArray* labels = [NSMutableArray array];
        for (const std::string& label : preview.labels) {
          [labels addObject:[NSString stringWithUTF8String:label.c_str()]];
        }
        NSDictionary* payload = @{
          @"type" : @"preview",
          @"requestId" : requestId,
          @"ok" : @(preview.ok),
          @"name" : [NSString stringWithUTF8String:preview.name.c_str()],
          @"key" : [NSString stringWithUTF8String:preview.key.c_str()],
          @"capo" : @(preview.capo),
          @"writtenKey" : [NSString stringWithUTF8String:preview.writtenKey.c_str()],
          @"labels" : labels,
          @"line" : @(preview.line),
          @"message" : [NSString stringWithUTF8String:preview.message.c_str()],
        };
        dispatch_async(dispatch_get_main_queue(), ^{
          [self evaluate:payload function:@"stagEasyImportResult"];
        });
      }
    });
  }
}

- (void)dealloc {
  [_statusTimer invalidate];
  [_levelTimer invalidate];
}

@end

int main(int argc, char** argv) {
  @autoreleasepool {
    if (argc > 1 && std::string(argv[1]) == "--selftest") {
      return AppCore::runSelfTest();
    }
    NSApplication* app = [NSApplication sharedApplication];
    static AppDelegate* delegate = [[AppDelegate alloc] init];
    [app setDelegate:delegate];
    [app setActivationPolicy:NSApplicationActivationPolicyRegular];
    [app run];
  }
  return 0;
}
