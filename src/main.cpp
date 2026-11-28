#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/binding/CurrencyRewardLayer.hpp>
#include <Geode/binding/GameStatsManager.hpp>

using namespace geode::prelude;

// Estrellas que le pusiste al nivel en Fake Rate (0 si no tiene)
static int getFakeStars(int levelID) {
    auto fakeRate = Loader::get()->getLoadedMod("hiimjustin000.fake_rate");
    if (!fakeRate) return 0;

    auto data = fakeRate->getSavedValue<matjson::Value>("fake-rate");
    if (!data.isArray()) return 0;

    for (auto const& item : data) {
        if (item["id"].asInt().unwrapOr(0) == levelID) {
            return static_cast<int>(item["stars"].asInt().unwrapOr(0));
        }
    }
    return 0;
}

class $modify(FakeRewardsLayer, PlayLayer) {
    struct Fields {
        int fakeStars = 0;
        int previousBest = 0;
        bool completeShown = false;
    };

    bool init(GJGameLevel* level, bool dontCreateObjects) {
        // Fake Rate solo actualiza sus datos guardados al guardar
        if (auto fakeRate = Loader::get()->getLoadedMod("hiimjustin000.fake_rate")) {
            if (auto res = fakeRate->saveData(); !res) {
                log::warn("No se pudo leer Fake Rate: {}", res.unwrapErr());
            }
        }
        int stars = getFakeStars(level->m_levelID.value());

        if (!PlayLayer::init(level, dontCreateObjects)) return false;
        m_fields->fakeStars = stars;
        return true;
    }

    bool canFake() {
        return m_level
            && m_level->m_stars.value() == 0   // solo niveles unrated
            && m_fields->fakeStars > 0         // con fake rate puesto
            && !m_isPracticeMode
            && !m_isTestMode;                  // ni con start pos
    }

    // Orbes totales ganados hasta cierto porcentaje, como en el juego
    int orbsAt(int percent) {
        int base = GameStatsManager::sharedState()->getBaseCurrency(
            m_fields->fakeStars, false, m_level->m_levelID.value()
        );
        if (percent >= 100) return base;
        return base * percent * 8 / 1000; // 80% proporcional
    }

    void destroyPlayer(PlayerObject* player, GameObject* object) {
        // Guardar el record antes de que el juego lo actualice
        if (m_level) m_fields->previousBest = m_level->m_normalPercent.value();
        PlayLayer::destroyPlayer(player, object);
    }

    // El juego solo llama esto cuando hay new best
    void showNewBest(bool newReward, int orbs, int diamonds, bool demonKey, bool noRetry, bool noTitle) {
        if (this->canFake() && Mod::get()->getSettingValue<bool>("new-best-orbs")) {
            int fake = this->orbsAt(this->getCurrentPercentInt())
                - this->orbsAt(m_fields->previousBest);
            if (fake > 0) {
                newReward = true;
                orbs = fake;
            }
        }
        PlayLayer::showNewBest(newReward, orbs, diamonds, demonKey, noRetry, noTitle);
    }

    void levelComplete() {
        PlayLayer::levelComplete();

        if (m_fields->completeShown || !this->canFake()) return;
        m_fields->completeShown = true;

        int amount = m_fields->fakeStars;
        bool platformer = m_level->isPlatformer();
        int stars = platformer ? 0 : amount;
        int moons = platformer ? amount : 0;

        auto win = CCDirector::get()->getWinSize();
        auto layer = CurrencyRewardLayer::create(
            0, stars, moons, 0,
            static_cast<CurrencySpriteType>(0), 0,
            static_cast<CurrencySpriteType>(0), 0,
            ccp(win.width / 2.f, win.height / 2.f),
            static_cast<CurrencyRewardType>(0),
            0.f, 1.f
        );
        if (!layer) return;

        // Para que el contador termine en total + premio
        layer->m_stars += stars;
        layer->m_moons += moons;
        if (layer->m_starsLabel) {
            layer->m_starsLabel->setString(fmt::to_string(layer->m_stars).c_str());
        }
        if (layer->m_moonsLabel) {
            layer->m_moonsLabel->setString(fmt::to_string(layer->m_moons).c_str());
        }
        this->addChild(layer, 1000);
    }

    void resetLevel() {
        PlayLayer::resetLevel();
        m_fields->completeShown = false;
    }
};
