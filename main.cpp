// Quest port of MenuFloaters by TheBlackParrot (MIT)
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>

#include "scotland2/shared/loader.hpp"
#include "paper2_scotland2/shared/logger.hpp"
#include "beatsaber-hook/shared/utils/il2cpp-functions.hpp"
#include "beatsaber-hook/shared/utils/hooking.hpp"
#include "custom-types/shared/register.hpp"
#include "bsml/shared/BSML.hpp"
#include "bsml/shared/BSML-Lite.hpp"

#include "GlobalNamespace/MainMenuViewController.hpp"
#include "HMUI/ViewController.hpp"
#include "UnityEngine/Animation.hpp"
#include "UnityEngine/AnimationClip.hpp"
#include "UnityEngine/AnimationState.hpp"
#include "UnityEngine/BoxCollider.hpp"
#include "UnityEngine/Color.hpp"
#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/Material.hpp"
#include "UnityEngine/Object.hpp"
#include "UnityEngine/Quaternion.hpp"
#include "UnityEngine/Random.hpp"
#include "UnityEngine/Renderer.hpp"
#include "UnityEngine/SpriteRenderer.hpp"
#include "UnityEngine/Transform.hpp"
#include "UnityEngine/Time.hpp"
#include "UnityEngine/XR/XRNode.hpp"
#include "GlobalNamespace/VRController.hpp"
#include "UnityEngine/Vector3.hpp"

using namespace UnityEngine;

static modloader::ModInfo modInfo{MOD_ID, VERSION, 0};
static constexpr auto logger = Paper::ConstLoggerContext("MenuFloaters");

// ---- config ----
static std::map<std::string, float> cfg = {
    {"enabled", 1}, {"count", 100}, {"hidePiles", 0}, {"sphere", 0},
    {"scaleX", 11}, {"scaleY", 3.5f}, {"scaleZ", 11}, {"radius", 9},
    {"minHeight", 0}, {"maxHeight", 1}, {"coalesce", 0.67f}, {"arrow", 0.1f},
    {"rgb", 0}, {"rgbSpeed", 0.2f}, {"rgbSpread", 1}, {"forceColor", 0}, {"randomColor", 0}, {"r", 1}, {"g", 1}, {"b", 1}};
static const char* cfgDir = "/sdcard/ModData/com.beatgames.beatsaber/Mods/MenuFloaters";

static void LoadCfg() {
    std::ifstream in(std::string(cfgDir) + "/config.txt");
    std::string key; float value;
    while (in >> key >> value)
        if (cfg.contains(key) && std::isfinite(value)) cfg[key] = value;
}
static void SaveCfg() {
    std::error_code ec;
    std::filesystem::create_directories(cfgDir, ec);
    std::ofstream out(std::string(cfgDir) + "/config.txt");
    for (auto& [key, value] : cfg) out << key << ' ' << value << '\n';
}

// ---- notes ----
static UnityW<GameObject> container;
static UnityW<Transform> environment;
static UnityW<GameObject> prefab;

static Vector3 RandomPosition() {
    float offset = cfg["radius"] / 2;
    float maxY = (cfg["scaleY"] + offset) * cfg["maxHeight"];
    // the PC version never used its minimum height setting; this one does
    float minY = cfg["sphere"] ? -maxY : maxY * std::min(cfg["minHeight"], cfg["maxHeight"]);
    float angle = Random::Range(-3.14159f, 3.14159f);
    float x = std::cos(angle) * cfg["scaleX"] + Random::Range(-offset, offset);
    float y = Random::Range(minY, maxY);
    float z = std::sin(angle) * cfg["scaleZ"] + Random::Range(-offset, offset);
    if (cfg["coalesce"] > 0 && maxY > 0) {
        float t = std::clamp(std::abs(y) / maxY * cfg["coalesce"], 0.0f, 1.0f);
        float targetY = y < 0 ? -cfg["scaleY"] : cfg["scaleY"];
        x += (0 - x) * t;
        y += (targetY - y) * t;
        z += (0 - z) * t;
    }
    return {x, y, z};
}

static void SetChildActive(Transform* parent, StringW name, bool active) {
    auto child = parent->Find(name);
    if (child) child->get_gameObject()->SetActive(active);
}

static void UpdateVisibility() {
    if (!container || !environment) return;
    container->SetActive(cfg["enabled"] != 0);
    bool showDefault = !(cfg["enabled"] && cfg["hidePiles"]);
    SetChildActive(environment.ptr(), "Notes", showDefault);
    SetChildActive(environment.ptr(), "PileOfNotes", showDefault);
}

static void SpawnNotes() {
    if (!container || !prefab) return;
    auto root = container->get_transform();
    while (root->get_childCount() > 0)
        Object::DestroyImmediate(root->GetChild(0)->get_gameObject());

    for (int i = 0; i < (int) cfg["count"]; i++) {
        auto note = Object::Instantiate(prefab.ptr(), root.ptr());
        note->SetActive(true);
        auto transform = note->get_transform();
        if (transform->get_childCount() == 0) continue;
        auto body = transform->GetChild(0);

        auto shadow = transform->Find("Shadow");
        if (shadow) Object::DestroyImmediate(shadow->get_gameObject());
        auto collider = body->GetComponent<BoxCollider*>();
        if (collider) Object::DestroyImmediate(collider);

        transform->set_position(RandomPosition());
        transform->set_localRotation(Quaternion::Euler(0, Random::Range(0.0f, 360.0f), Random::Range(-15.0f, 15.0f)));

        if (Random::get_value() < cfg["arrow"]) {
            SetChildActive(body.ptr(), "NoteArrow", true);
            SetChildActive(body.ptr(), "NoteArrowGlow", true);
        }

        auto renderer = body->GetComponent<Renderer*>();
        if (renderer) {
            if (cfg["forceColor"]) {
                Color color = cfg["randomColor"] ? Color::HSVToRGB(Random::get_value(), 1, 1)
                                                 : Color(cfg["r"], cfg["g"], cfg["b"], 1);
                renderer->get_material()->set_color(color);
                auto glow = body->Find("NoteArrowGlow");
                if (glow) {
                    auto sprite = glow->GetComponent<SpriteRenderer*>();
                    if (sprite) sprite->set_color(Color(color.r, color.g, color.b, 0.5f));
                }
            }
            if (cfg["sphere"]) renderer->get_material()->SetFloat("_FogHeightOffset", 99999.0f);
        }

        auto animation = note->GetComponent<Animation*>();
        if (animation && animation->get_clip()) {
            auto state = animation->get_Item(animation->get_clip()->get_name());
            if (state) {
                state->set_speed(Random::Range(0.9f, 1.1f));
                state->set_time(Random::Range(0.0f, 30.0f));
            }
        }
    }
}

static void Setup() {
    if (container) { UpdateVisibility(); return; }
    auto env = GameObject::Find("DefaultMenuEnvironment");
    if (!env) { logger.error("DefaultMenuEnvironment not found"); return; }
    environment = env->get_transform();
    auto notes = environment->Find("Notes");
    if (!notes) { logger.error("Notes object not found"); return; }
    auto source = notes->Find("LevitatingNote");
    if (!source) { logger.error("LevitatingNote not found"); return; }
    prefab = source->get_gameObject();
    container = GameObject::New_ctor("MenuFloaters");
    container->get_transform()->SetParent(environment.ptr(), false);
    SpawnNotes();
    UpdateVisibility();
}

// ---- rgb ----
static void UpdateRGB() {
    if (!cfg["rgb"] || !container || !container->get_activeInHierarchy()) return;
    if (Time::get_frameCount() % 3 != 0) return;
    auto root = container->get_transform();
    int total = root->get_childCount();
    for (int i = 0; i < total; i++) {
        auto note = root->GetChild(i);
        if (note->get_childCount() == 0) continue;
        auto body = note->GetChild(0);
        float offset = cfg["rgbSpread"] ? (float) i / total : 0;
        Color color = Color::HSVToRGB(std::fmod(Time::get_time() * cfg["rgbSpeed"] + offset, 1.0f), 1, 1);
        auto renderer = body->GetComponent<Renderer*>();
        if (renderer) renderer->get_material()->set_color(color);
        auto glow = body->Find("NoteArrowGlow");
        if (glow) {
            auto sprite = glow->GetComponent<SpriteRenderer*>();
            if (sprite) sprite->set_color(Color(color.r, color.g, color.b, 0.5f));
        }
    }
}

MAKE_HOOK_MATCH(ControllerUpdate, &GlobalNamespace::VRController::Update, void, GlobalNamespace::VRController* self) {
    ControllerUpdate(self);
    if (self->get_node().value__ == UnityEngine::XR::XRNode::RightHand.value__) UpdateRGB();
}

// ---- settings menu ----
static void Toggle(Transform* parent, StringW label, std::string key) {
    BSML::Lite::CreateToggle(parent, label, cfg[key] != 0, [key](bool v) {
        cfg[key] = v; SaveCfg(); UpdateVisibility();
    });
}
static void Slider(Transform* parent, StringW label, std::string key, float step, float min, float max, float shown = 1) {
    BSML::Lite::CreateSliderSetting(parent, label, step, cfg[key] * shown, min, max, [key, shown](float v) {
        cfg[key] = v / shown; SaveCfg();
    });
}

static void SettingsActivated(HMUI::ViewController* self, bool firstActivation, bool, bool) {
    if (!firstActivation) return;
    auto box = BSML::Lite::CreateScrollableSettingsContainer(self->get_transform());
    Transform* p = box->get_transform().ptr();
    BSML::Lite::CreateUIButton(p, "Update Notes", []() { SpawnNotes(); UpdateVisibility(); });
    Toggle(p, "Mod Enabled", "enabled");
    Slider(p, "Note Count", "count", 5, 0, 500);
    Toggle(p, "Disable Default Piles", "hidePiles");
    Toggle(p, "Spherical Spawning Area", "sphere");
    Slider(p, "Spawn Area X", "scaleX", 0.25f, 1, 50);
    Slider(p, "Spawn Area Y", "scaleY", 0.25f, 1, 50);
    Slider(p, "Spawn Area Z", "scaleZ", 0.25f, 1, 50);
    Slider(p, "Spawn Radius", "radius", 0.1f, 0, 20);
    Slider(p, "Min Spawn Height %", "minHeight", 1, 0, 100, 100);
    Slider(p, "Max Spawn Height %", "maxHeight", 1, 0, 100, 100);
    Slider(p, "Center Coalesce %", "coalesce", 1, 0, 100, 100);
    Slider(p, "Arrow Note Chance %", "arrow", 1, 0, 100, 100);
    BSML::Lite::CreateToggle(p, "RGB Mode", cfg["rgb"] != 0, [](bool v) {
        cfg["rgb"] = v; SaveCfg();
        if (!v) { SpawnNotes(); UpdateVisibility(); }  // restore normal colors
    });
    Slider(p, "RGB Speed %", "rgbSpeed", 5, 5, 100, 100);
    Toggle(p, "RGB Rainbow Spread", "rgbSpread");
    Toggle(p, "Force Note Color", "forceColor");
    Toggle(p, "Use Random Color", "randomColor");
    BSML::Lite::CreateColorPicker(p, "Color", Color(cfg["r"], cfg["g"], cfg["b"], 1), [](Color c) {
        cfg["r"] = c.r; cfg["g"] = c.g; cfg["b"] = c.b; SaveCfg();
    });
}

MAKE_HOOK_MATCH(MainMenuHook, &GlobalNamespace::MainMenuViewController::DidActivate, void,
        GlobalNamespace::MainMenuViewController* self, bool firstActivation, bool addedToHierarchy, bool screenSystemEnabling) {
    MainMenuHook(self, firstActivation, addedToHierarchy, screenSystemEnabling);
    Setup();
}

extern "C" __attribute__((visibility("default"))) void setup(CModInfo* info) {
    *info = modInfo.to_c();
    LoadCfg();
}

extern "C" __attribute__((visibility("default"))) void late_load() {
    il2cpp_functions::Init();
    custom_types::Register::AutoRegister();
    BSML::Init();
    BSML::Register::RegisterSettingsMenu("MenuFloaters", SettingsActivated, false);
    INSTALL_HOOK(logger, MainMenuHook);
    INSTALL_HOOK(logger, ControllerUpdate);
}
