#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace uniwind::engine {

using SymbolId = uint32_t;
using ShadowTag = int32_t;
using SurfaceId = int32_t;
using RuntimeEpoch = uint64_t;

inline constexpr SymbolId kInvalidSymbol = 0;

// Mirrors packages/uniwind/src/common/consts.ts StyleDependency as a bitmask
enum StyleDependencyBit : uint16_t {
    DepNone           = 0,
    DepColorScheme    = 1 << 1,
    DepTheme          = 1 << 2,
    DepDimensions     = 1 << 3,
    DepOrientation    = 1 << 4,
    DepInsets         = 1 << 5,
    DepFontScale      = 1 << 6,
    DepRtl            = 1 << 7,
    DepAdaptiveThemes = 1 << 8,
    DepVariables      = 1 << 9,
    DepAll            = 0x03FE,
};

enum ComponentStateBit : uint8_t {
    StateNone        = 0,
    StateDisabled    = 1 << 0,
    StateFocused     = 1 << 1,
    StatePressed     = 1 << 2,
    StateHovered     = 1 << 3,
    StateScopedTheme = 1 << 4,
    StateScopedRtl   = 1 << 5,
};

enum GroupStateBit : uint8_t {
    GroupStateNone     = 0,
    GroupStateActive   = 1 << 0,
    GroupStateFocus    = 1 << 1,
    GroupStateDisabled = 1 << 2,
    GroupStateHover    = 1 << 3,
};

enum class ComponentType : uint8_t {
    Unknown = 0,
    View,
    Text,
    Pressable,
    TextInput,
    ScrollView,
    Image,
    ImageBackground,
    SafeAreaView,
    FlatList,
    SectionList,
    VirtualizedList,
    Switch,
    ActivityIndicator,
    Modal,
    TouchableOpacity,
    TouchableHighlight,
    TouchableWithoutFeedback,
    Button,
    RefreshControl,
    KeyboardAvoidingView,
    InputAccessoryView,
    Custom,
};

enum class Orientation : uint8_t {
    Portrait = 0,
    Landscape = 1,
};

enum class ColorScheme : uint8_t {
    Light = 0,
    Dark = 1,
};

struct SafeAreaInsets {
    double top = 0.0;
    double right = 0.0;
    double bottom = 0.0;
    double left = 0.0;
    double imeBottom = 0.0;

    bool operator==(const SafeAreaInsets& other) const = default;
};

struct RuntimeMetrics {
    double screenWidth = 390.0;
    double screenHeight = 844.0;
    SafeAreaInsets insets{};
    double fontScale = 1.0;
    double pixelRatio = 3.0;
    double hairlineWidth = 0.333333;
    double remBase = 16.0;
    bool rtl = false;
    bool adaptiveThemes = true;
    Orientation orientation = Orientation::Portrait;
    ColorScheme colorScheme = ColorScheme::Light;
    SymbolId currentThemeId = kInvalidSymbol;
    RuntimeEpoch epoch = 1;
};

enum class ThemeTransitionPreset : uint8_t {
    None = 0,
    Fade,
    Blur,
    SlideLeft,
    SlideRight,
    SlideUp,
    SlideDown,
    CircleTopLeft,
    CircleTopRight,
    CircleBottomLeft,
    CircleBottomRight,
    CircleCenter,
    CircleFromTap,
};

struct ThemeTransitionConfig {
    ThemeTransitionPreset preset = ThemeTransitionPreset::None;
    uint32_t durationMs = 350;
    double originX = -1.0;
    double originY = -1.0;
    bool hasExplicitOrigin = false;
};

enum class InsetEdge : uint8_t {
    Top = 0,
    Right = 1,
    Bottom = 2,
    Left = 3,
    ImeBottom = 4,
};

enum class ValueKind : uint8_t {
    Number = 0,
    Color,       // Packed 0xAARRGGBB
    String,      // Interned SymbolId
    Percent,     // double percentage (e.g. 50.0 -> "50%")
    VarRef,      // CSS variable SymbolId + optional fallback
    InsetRef,    // Native safe-area/IME inset * scale + offset
    ViewportW,   // screenWidth * (factor / 100.0)
    ViewportH,   // screenHeight * (factor / 100.0)
    Rem,         // value * remBase * (scaled ? fontScale : 1.0)
    Hairline,    // hairlineWidth * factor
    Bool,        // boolean prop value
};

struct StyleValue {
    ValueKind kind = ValueKind::Number;
    double numberVal = 0.0;
    double offsetVal = 0.0;
    uint32_t u32Val = 0;      // Color ARGB, SymbolId, or InsetEdge
    uint32_t fallbackU32 = 0; // Optional fallback color/symbol
    bool flag = false;        // e.g. fontScale scaling or boolean value

    static StyleValue number(double v) {
        StyleValue sv;
        sv.kind = ValueKind::Number;
        sv.numberVal = v;
        return sv;
    }

    static StyleValue color(uint32_t argb) {
        StyleValue sv;
        sv.kind = ValueKind::Color;
        sv.u32Val = argb;
        return sv;
    }

    static StyleValue internedString(SymbolId sym) {
        StyleValue sv;
        sv.kind = ValueKind::String;
        sv.u32Val = sym;
        return sv;
    }

    static StyleValue percent(double pct) {
        StyleValue sv;
        sv.kind = ValueKind::Percent;
        sv.numberVal = pct;
        return sv;
    }

    static StyleValue varRef(SymbolId varSym, double fallbackNum = 0.0, uint32_t fallbackColor = 0) {
        StyleValue sv;
        sv.kind = ValueKind::VarRef;
        sv.u32Val = varSym;
        sv.numberVal = fallbackNum;
        sv.fallbackU32 = fallbackColor;
        return sv;
    }

    static StyleValue inset(InsetEdge edge, double scale = 1.0, double offset = 0.0) {
        StyleValue sv;
        sv.kind = ValueKind::InsetRef;
        sv.u32Val = static_cast<uint32_t>(edge);
        sv.numberVal = scale;
        sv.offsetVal = offset;
        return sv;
    }

    static StyleValue vw(double pct) {
        StyleValue sv;
        sv.kind = ValueKind::ViewportW;
        sv.numberVal = pct;
        return sv;
    }

    static StyleValue vh(double pct) {
        StyleValue sv;
        sv.kind = ValueKind::ViewportH;
        sv.numberVal = pct;
        return sv;
    }

    static StyleValue rem(double r, bool applyFontScale = false) {
        StyleValue sv;
        sv.kind = ValueKind::Rem;
        sv.numberVal = r;
        sv.flag = applyFontScale;
        return sv;
    }

    static StyleValue hairline(double mult = 1.0) {
        StyleValue sv;
        sv.kind = ValueKind::Hairline;
        sv.numberVal = mult;
        return sv;
    }

    static StyleValue boolean(bool b) {
        StyleValue sv;
        sv.kind = ValueKind::Bool;
        sv.flag = b;
        return sv;
    }
};

struct MediaPredicate {
    double minWidth = -1.0;
    double maxWidth = -1.0;
    double minHeight = -1.0;
    double maxHeight = -1.0;
    int8_t orientation = -1; // -1 = any, 0 = Portrait, 1 = Landscape
    int8_t colorScheme = -1; // -1 = any, 0 = Light, 1 = Dark
    int8_t rtl = -1;         // -1 = any, 0 = LTR, 1 = RTL
    SymbolId themeId = kInvalidSymbol; // kInvalidSymbol = any theme
};

struct StyleEntryIR {
    SymbolId propId = kInvalidSymbol;
    StyleValue value{};
    bool isImportant = false;
};

struct StyleRuleIR {
    SymbolId classId = kInvalidSymbol;
    uint16_t depMask = DepNone;
    uint8_t requiredStateMask = StateNone;
    uint8_t requiredGroupMask = GroupStateNone;
    SymbolId groupNameId = kInvalidSymbol; // kInvalidSymbol = unnamed default group
    MediaPredicate media{};
    uint32_t complexity = 0;
    uint32_t importantComplexity = 1000000;
    std::vector<StyleEntryIR> entries;
};

enum class ResolvedKind : uint8_t {
    Number = 0,
    Color,
    String,
    Percent,
    Bool,
    Unset, // Explicitly resets a previously applied prop to Fabric/Yoga default
};

struct ResolvedValue {
    ResolvedKind kind = ResolvedKind::Number;
    double numberVal = 0.0;
    uint32_t u32Val = 0;
    bool boolVal = false;

    static ResolvedValue unset() noexcept {
        ResolvedValue v{};
        v.kind = ResolvedKind::Unset;
        return v;
    }

    bool operator==(const ResolvedValue& o) const {
        if (kind != o.kind) return false;
        switch (kind) {
            case ResolvedKind::Number:
            case ResolvedKind::Percent:
                return numberVal == o.numberVal;
            case ResolvedKind::Color:
            case ResolvedKind::String:
                return u32Val == o.u32Val;
            case ResolvedKind::Bool:
                return boolVal == o.boolVal;
            case ResolvedKind::Unset:
                return true;
        }
        return false;
    }
};

struct ResolvedProp {
    SymbolId propId = kInvalidSymbol;
    ResolvedValue value{};

    bool operator==(const ResolvedProp& o) const = default;
};

using ResolvedStyleList = std::vector<ResolvedProp>;

} // namespace uniwind::engine
