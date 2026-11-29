#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/EndLevelLayer.hpp>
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
        // Premio de la ultima vez que se completo el nivel
        int endOrbs = 0;
        int endStars = 0;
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
        log::info("Nivel {}: {} estrellas en Fake Rate", level->m_levelID.value(), stars);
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

    // Entrega los orbes que faltan hasta ese porcentaje y los marca como reclamados
    int claimOrbs(int percent) {
        auto key = fmt::format("claimed-orbs-{}", m_level->m_levelID.value());
        int claimed = Mod::get()->getSavedValue<int>(key);
        int reward = this->orbsAt(percent) - claimed;
        if (reward <= 0) return 0;
        Mod::get()->setSavedValue<int>(key, claimed + reward);
        return reward;
    }

    // Las estrellas se entregan una sola vez, como en un rate real
    int claimStars() {
        auto key = fmt::format("claimed-stars-{}", m_level->m_levelID.value());
        if (Mod::get()->getSavedValue<bool>(key)) return 0;
        Mod::get()->setSavedValue<bool>(key, true);
        return m_fields->fakeStars;
    }

    // El juego solo llama esto cuando hay new best
    void showNewBest(bool newReward, int orbs, int diamonds, bool demonKey, bool noRetry, bool noTitle) {
        if (this->canFake() && Mod::get()->getSettingValue<bool>("new-best-orbs")) {
            int fake = this->claimOrbs(this->getCurrentPercentInt());
            if (fake > 0) {
                newReward = false; // titulo "New Best", no "New Reward"
                orbs = fake;
            }
        }
        PlayLayer::showNewBest(newReward, orbs, diamonds, demonKey, noRetry, noTitle);
    }

    void levelComplete() {
        // Calcular el premio antes de que se cree la pantalla final
        bool fake = this->canFake();
        m_fields->endOrbs = fake ? this->claimOrbs(100) : 0;
        m_fields->endStars = fake ? this->claimStars() : 0;
        PlayLayer::levelComplete();
    }
};

class $modify(FakeEndLayer, EndLevelLayer) {
    // El juego dibuja la pantalla (estrellas, orbes, animacion y sonido).
    // Solo le prestamos los valores falsos mientras la arma y los devolvemos.
    void customSetup() {
        auto play = static_cast<FakeRewardsLayer*>(m_playLayer);
        if (!play || !play->canFake()) return EndLevelLayer::customSetup();

        int stars = play->m_fields->endStars;
        int orbs = play->m_fields->endOrbs;
        // Ya estaba todo reclamado: pantalla normal
        if (stars <= 0 && orbs <= 0) return EndLevelLayer::customSetup();

        auto level = play->m_level;
        int oldStars = level->m_stars.value();
        bool oldEndStars = play->m_endLayerStars;
        int oldOrbs = play->m_orbs;

        level->m_stars = stars;
        play->m_endLayerStars = stars > 0;
        play->m_orbs = orbs;

        EndLevelLayer::customSetup();

        level->m_stars = oldStars;
        play->m_endLayerStars = oldEndStars;
        play->m_orbs = oldOrbs;
    }
};
