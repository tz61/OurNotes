#include "gui/colors.h"

namespace on::gui {

const Colors& themeColors(Theme theme)
{
    static const Colors light{false,
                              QColor("#ffffff"), QColor("#f2f3f6"), QColor("#ffffff"), QColor("#f2f3f6"),
                              QColor("#ffffff"), QColor("#e9ebf0"), QColor("#15171c"), QColor("#5d6471"),
                              QColor("#868e9d"), QColor("#17000000"), QColor("#d5d9e1"), QColor("#2b5fdd"),
                              QColor("#ffffff"), QColor("#1c2b5fdd"), QColor("#dbe5fb"), QColor("#cf2f3b"),
                              QColor("#dfe1e6"), QColor("#59101420"), QColor("#2b5fdd"), QColor("#7a4fc0")};
    static const Colors dark{true,
                             QColor("#121317"), QColor("#121317"), QColor("#1e2026"), QColor("#1a1c21"),
                             QColor("#282b33"), QColor("#292c34"), QColor("#eceef3"), QColor("#a2a8b5"),
                             QColor("#7f8695"), QColor("#1cffffff"), QColor("#3a3e48"), QColor("#84a9ff"),
                             QColor("#0c1b3f"), QColor("#3384a9ff"), QColor("#2a3a61"), QColor("#ff8080"),
                             QColor("#24262c"), QColor("#8c000000"), QColor("#84a9ff"), QColor("#c0a2f5")};
    // A head-up display: near black, with panes of deep teal, mint for what counts, and a
    // little yellow and red
    static const Colors hud{true,
                            QColor("#05060a"), QColor("#05060a"), QColor("#0c1a1d"), QColor("#0a171a"),
                            QColor("#10272a"), QColor("#143034"), QColor("#d3dcda"), QColor("#98aaa7"),
                            QColor("#6c807d"), QColor("#2e5fe3c8"), QColor("#24484b"), QColor("#5fe3c8"),
                            QColor("#04211c"), QColor("#335fe3c8"), QColor("#153f3d"), QColor("#ff4a50"),
                            QColor("#0b1416"), QColor("#a6000000"), QColor("#e2c04a"), QColor("#e2c04a")};
    return theme == Theme::Hud ? hud : theme == Theme::Dark ? dark : light;
}

} // namespace on::gui
