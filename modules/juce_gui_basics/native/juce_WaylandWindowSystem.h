/*
 // Copyright (c) 2025 Timothy Schoen
 // Distributed under the GPLv3 license
 */

namespace juce
{

struct WaylandInputState;
struct WaylandPipeTransfer;
struct WaylandWindow;
struct WaylandDisplay;
struct WaylandShmBuffer;
struct WaylandCursor
{
    int standardCursor;
    WaylandShmBuffer* cursorImage;
};

template<typename TypeID>
class MultiTouchMapper;

enum class MouseEventFlags
{
    none,
    down,
    up,
    upAndCancel
};

class WaylandWindowSystem : public DeletedAtShutdown
{
public:
    struct InputForwarder
    {
        const wl_keyboard_listener* keyboard = nullptr;
        const wl_pointer_listener* pointer = nullptr;
        void* data = nullptr;
        bool (*consumed) (void*) = nullptr;
        bool (*hasKeyboardFocus) (void*) = nullptr;
        void (*releaseFocus) (void*) = nullptr;
        void (*reset) (void*) = nullptr;
        std::shared_ptr<void> lifetime {};
    };

    // Message-thread only. Optional lifetime ownership survives callbacks and final reset.
    // Without it, the caller must keep the target alive through reset.
    // Listeners receive a duplicate keymap FD and must close it. Do not install
    // these listeners on the host's proxies. Detach before destroying the target.
    // consumed is queried only after key/button. Attach replays current input and
    // returns zero on failure; only its returned token may detach that registration.
    // Forget an embedded surface before destroying it to prevent stale focus replay.
    uint64 attachInputForwarder (const InputForwarder&);
    void detachInputForwarder (uint64 registration);
    void forgetInputSurface (wl_surface*);
    wl_seat* getSeat() const noexcept { return seat; }

    bool isWaylandAvailable();
    bool isTouchAvailable();

    // When latched true, Component::createNewPeer skips the Wayland
    // backend and falls through to LinuxComponentPeer (X11) even on
    // a Wayland session. The flag is latched (NOT one-shot): it stays
    // set until the caller clears it explicitly. Thread-local storage
    // so concurrent UI threads don't fight over the flag (peer
    // creation is message-thread-only in practice, so this is mostly
    // defensive).
    //
    // Why latched and not consume-on-read: TopLevelWindow ctor +
    // setUsingNativeTitleBar + setResizable + lookAndFeelChanged each
    // independently call recreateDesktopWindow → addToDesktop →
    // createNewPeer. A one-shot flag only helps the first one; the
    // recreations afterwards revert to wl_surface, which leaves the
    // most-recent (Wayland) peer visible and the X11 peer destroyed.
    //
    // Use case: hosts that need an X11 toplevel for plugin XEmbed -
    // VST3 IPlugView::attached takes "X11EmbedWindowID", LV2 uses
    // LV2_UI__X11UI, and JUCE-based plugins assume X11 in their
    // editor's renderer when loaded as a shared library on Linux.
    // Caller pattern: set true before the wrapper's ctor base init,
    // clear false at the end of the ctor body.
    static void setSkipForPeerCreation (bool);
    static bool shouldSkipForPeerCreation();
    
    ModifierKeys getNativeRealtimeModifiers();
    Point<float> getCurrentMousePosition();
    
    // Window management
    WaylandWindow* findWindowBySurface (wl_surface* surface);
    WaylandWindow* createWindow (bool isSubsurface, ComponentPeer* peer, bool alwaysOnTop, WaylandWindow* parent = nullptr);
    void destroyWindow (WaylandWindow* window);
    void setBounds (WaylandWindow* window, Rectangle<int> bounds);
    Rectangle<int> getBounds (WaylandWindow* window);
    void blitToWindow (WaylandWindow* window, const juce::Image& image, Rectangle<int> bounds, Rectangle<int> totalArea);
    void setTitle (WaylandWindow* window, const String& title);
    WaylandWindow* getWaylandWindowForPeer (ComponentPeer* peer);
    void startHostManagedResize (WaylandWindow* window, ResizableBorderComponent::Zone zone);
    void toFront (WaylandWindow* window, bool enforce);
    void toBehind (WaylandWindow* window, WaylandWindow* otherWindow);
    void setVisible (WaylandWindow* window, bool shouldBeVisible);
    void setFullscreen (WaylandWindow* window, bool shouldBeFullscreen);
    void setMinimised (WaylandWindow* window, bool shouldBeMinimised);
    bool isFullscreen (WaylandWindow* window);
    bool isMinimised (WaylandWindow* window);
    void updateConstraints (WaylandWindow* window) const;
    
    bool isKeyCurrentlyDown (int keyCode);
    
    wl_surface* getSurfaceForWindow (WaylandWindow* window);
    void commit (WaylandWindow* window);
    // Latch child changes now, or on the next configured content frame. False for unknown surfaces.
    bool commitEmbeddedChildren (wl_surface*);
    bool isSurfaceMapped (wl_surface*) const;
    void requestFrame (WaylandWindow* window);
    
    // Cursor interface
    WaylandCursor createCustomMouseCursorInfo (const Image& image, Point<int> hotspot);
    void deleteMouseCursor (WaylandCursor cursorHandle);
    WaylandCursor createStandardMouseCursor (MouseCursor::StandardCursorType cursor);
    void showCursor (WaylandCursor cursorHandle);
    
    // Drag and drop interface
    bool externalDragFileInit (WaylandWindow*, const StringArray& files, bool canMove, std::function<void()>&& callback);
    bool externalDragTextInit (WaylandWindow*, const String& text, std::function<void()>&& callback);
    
    // Clipboard interface
    void copyTextToClipboard (const String&);
    String getTextFromClipboard();
    
    wl_display* getDisplay() { return display; }
    wl_compositor* getCompositor() { return compositor; }
    wl_shm* getShm() { return shm; }
    
    void grabFocus (WaylandWindow* window);
    bool isFocused (WaylandWindow* window);
    
    Array<Displays::Display> findDisplays (float masterScale);
    int getScaleFactorForWindow (WaylandWindow* window);
    
private:
    WaylandWindowSystem();
    ~WaylandWindowSystem() override;

    // Setup global callbacks
    void setupGlobalInput();
    void setupDisplay (wl_output* output);
    void setupKeymap (int fd, uint32_t size);
    void setupDataDeviceCallbacks();
    
    void updateRegions (WaylandWindow* window) const;
    
    // Cursor internals
    void updateCursor();
    void loadStandardCursors();
    
    // Drag and drop helpers
    void setupDragSource (WaylandWindow* window, bool isText, bool canMoveFiles);
    void writeDataToFd (int fd, const String& data) const;
    void readOfferData (wl_data_offer*, const String& mimeType, std::function<void (const String&)> callback);
    void releaseOffer (wl_data_offer*);
    
    // Z-order management
    void enforceOrder();
    auto findInZOrder (WaylandWindow* window) { return std::find (zOrder.begin(), zOrder.end(), window); }
    
    // Input event handling
    void handleMouseEvent (WaylandWindow* window);
    void handleTouchEvent (WaylandWindow* window, Point<float> localPos, int touchIndex, MouseEventFlags eventType);
    void handleKeyEvent (WaylandWindow* window, uint32_t waylandKey, bool pressed, bool dispatchToWidgets);
    void handleKeyRepeat();
    void updateMouseModifiers (uint32_t button, bool pressed);
    
    wl_display* display = nullptr;
    wl_registry* registry = nullptr;
    wl_compositor* compositor = nullptr;
    wl_subcompositor* subcompositor = nullptr;
    wl_shm* shm = nullptr;
    wl_seat* seat = nullptr;
    libdecor* decorator = nullptr;
    
    xkb_state* xkbState = nullptr;
    xkb_context* xkbContext = nullptr;
    xkb_keymap* keymap = nullptr;
    
    wl_cursor_theme* cursorTheme = nullptr;
    wl_surface* cursorSurface = nullptr;
    wl_callback* cursorFrameCallback = nullptr;
    WaylandCursor currentCursor;
    std::map<int, wl_cursor*> standardCursors;
    std::map<void*, std::unique_ptr<WaylandShmBuffer>> customCursors;
    
    std::unordered_map<wl_surface*, WaylandWindow*> surfaceToWindow;
    
    std::vector<WaylandDisplay> displays;
    std::vector<WaylandWindow*> zOrder;
    
    // Input focus tracking
    WaylandWindow* keyboardFocused = nullptr;
    WaylandWindow* pointerFocused = nullptr;
    WaylandWindow* lastFocusedWindow = nullptr;
    
    // Global input objects
    wl_keyboard* globalKeyboard = nullptr;
    wl_pointer* globalPointer = nullptr;
    wl_touch* globalTouch = nullptr;
    
    TimedCallback keyRepeater = TimedCallback ([this](){ handleKeyRepeat(); });
    std::pair<int, juce_wchar> lastKey;
    std::set<int> keysCurrentlyDown;
    int keyRepeatRate = 0, keyRepeatDelay = 0;
    
    Point<float> currentMousePosition;
    uint32_t currentMouseSerial = 0;
    uint32_t grabSerial = 0;
    uint32_t currentMouseTime = 0;
    
    uint32_t currentTouchTime = 0;
    std::unique_ptr<MultiTouchMapper<int32>> currentTouches;
    bool hasTouch = false;
    bool hasMouse = false;
    bool hasKeyboard = false;
    
    wl_data_device_manager* dataDeviceManager = nullptr;
    wl_data_device* dataDevice = nullptr;
    wl_data_source* dragSource = nullptr;
    wl_data_source* clipboardSource = nullptr;
    
    // For sending drag and drop
    std::function<void()> dragCompletionCallback;
    StringArray dragFiles;
    String dragText;
    
    // For receiving drag and drop
    ComponentPeer::DragInfo currentDragInfo;
    wl_data_offer* currentOffer = nullptr;
    WaylandWindow* dragTargetWindow = nullptr;
    struct OfferTypes { String text; bool files = false; };
    std::map<wl_data_offer*, OfferTypes> offers;
  
    // Clipboard state
    String currentClipboardText;
    String publishedClipboardText;
    wl_data_offer* clipboardOffer = nullptr;
    uint64 clipboardGeneration = 0;
    bool clipboardTextCurrent = true;
    WaylandPipeTransfer* activeTransfer = nullptr;
  
    std::unique_ptr<WaylandInputState> inputState;
    bool initialised = false;
  
public:
    JUCE_DECLARE_SINGLETON_INLINE (WaylandWindowSystem, false)
};

} // namespace juce
