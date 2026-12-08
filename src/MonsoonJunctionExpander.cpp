#include <rack.hpp>
#include "MonsoonJunctionExpander.hpp"
#include "Monsoon.hpp"
#include "ui/RedScrew.hpp"
#include "ui/ConnectMark.hpp"
#include "ui/VisualExpanderHelpers.hpp"
#include "ui/ModuleLookup.hpp"   // THE lookup authority: lookupMonsoon (CC_PROMPT_MODULE_LOOKUP_AUTHORITY_START)
#include "ui/SvgPanelKit.hpp"

using namespace rack;

// Label-row geometry for draw(). MUST track gen_junction.py's ROWS — this was a
// STALE COPY at 14mm pitch ({60,74,88,102,116}) while the SVG had moved to 12mm
// ({68,80,92,104,116}), so every label but ACC drifted off its row: NOTE floated
// 14mm above its jack and VAR sat exactly on NOTE's jack row. Fixed 2026-12-08
// alongside the QMIX row; both are now the generator's six rows at 11mm pitch.
static const float SG_ROWS[6]  = {61.0f, 72.0f, 83.0f, 94.0f, 105.0f, 116.0f};
static const float SG_JACK_X   = 14.0f;
static const float SG_ATT_X    = 30.0f;

struct MonsoonJunctionExpanderWidget : ModuleWidget,
    dotModular::Compose<MonsoonJunctionExpanderWidget,
                        dotModular::ShapeQuery, dotModular::Bind, dotModular::Reload> {
    std::shared_ptr<rack::window::Svg> panelSvgDark, panelSvgLight;
    int lastThemeLight = -1;
    redDot::ConnectMark* connectMark = nullptr;

    MonsoonJunctionExpanderWidget(MonsoonJunctionExpander* mod) {
        setModule(mod);
        const char* darkPath  = "res/panels/Junction_panel_dark.svg";
        const char* lightPath = "res/panels/Junction_panel_light.svg";
        panelSvgDark  = APP->window->loadSvg(asset::plugin(pluginInstance, darkPath));
        panelSvgLight = APP->window->loadSvg(asset::plugin(pluginInstance, lightPath));
        loadPanel(asset::plugin(pluginInstance, darkPath));
        redDot::addRedScrews(this);

        // Controls bound by id from the kit (#components). gen_junction.py emits
        // input_JUNCTION_<NAME>_CV / param_JUNCTION_<NAME>_ATT for the 6 rows.
        const char* nm[6] = {"NOTEVAL","VARIATION","LEGATO","REST","ACCENT","QMIX"};
        const int cvId[6]  = { MonsoonIds::JUNCTION_NOTEVAL_CV, MonsoonIds::JUNCTION_VARIATION_CV,
            MonsoonIds::JUNCTION_LEGATO_CV, MonsoonIds::JUNCTION_REST_CV, MonsoonIds::JUNCTION_ACCENT_CV,
            MonsoonIds::JUNCTION_QMIX_CV };
        const int attId[6] = { MonsoonIds::JUNCTION_NOTEVAL_ATT, MonsoonIds::JUNCTION_VARIATION_ATT,
            MonsoonIds::JUNCTION_LEGATO_ATT, MonsoonIds::JUNCTION_REST_ATT, MonsoonIds::JUNCTION_ACCENT_ATT,
            MonsoonIds::JUNCTION_QMIX_ATT };
        for (int r = 0; r < 6; ++r) {
            bindInput<PJ301MPort>(std::string("input_JUNCTION_") + nm[r] + "_CV",  cvId[r]);
            bindParam<Trimpot>   (std::string("param_JUNCTION_") + nm[r] + "_ATT", attId[r]);
        }

        // dot.modular connect mark — full brand colour when attached to a Monsoon
        // core, greyed when not. Placed at the SVG marker id="light_connect"
        // (repositionable in the generator).
        if (auto* s = findNamed("light_connect")) {
            connectMark = redDot::makeConnectMark(module, centerOf(s), mm2px(8.f));
            addChild(connectMark);
        }
    }

    void step() override {
        ModuleWidget::step();
        kitStep();
        if (!module) return;
        Monsoon* m = redDot::lookupMonsoon(module);
        int wantLight = (m && m->lightTheme) ? 1 : 0;
        if (wantLight != lastThemeLight) {
            lastThemeLight = wantLight;
            for (Widget* child : children) {
                if (auto* sp = dynamic_cast<app::SvgPanel*>(child)) {
                    sp->setBackground(wantLight ? panelSvgLight : panelSvgDark);
                    break;
                }
            }
        }
    }

    void draw(const DrawArgs& args) override {
        ModuleWidget::draw(args);
        NVGcontext* vg = args.vg;
        std::shared_ptr<window::Font> font = APP->window->uiFont;
        if (!font) return;
        nvgFontFaceId(vg, font->handle);
        nvgFillColor(vg, nvgRGB(0xc8, 0xcc, 0xd4));
        nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
        auto T = [&](float xmm, float ymm, float sz, const char* s){
            nvgFontSize(vg, sz); nvgText(vg, mm2px(xmm), mm2px(ymm), s, nullptr);
        };
        T(20.f, 50.f, 8.f, "JUNCTION");
        const char* lbl[6] = {"NOTE","VAR","LEG","REST","ACC","QMIX"};
        for (int r = 0; r < 6; ++r) T((SG_JACK_X+SG_ATT_X)/2.f, SG_ROWS[r]-5.f, 6.f, lbl[r]);
    }
};

Model* modelMonsoonJunctionExpander =
    createModel<MonsoonJunctionExpander, MonsoonJunctionExpanderWidget>("Junction");
