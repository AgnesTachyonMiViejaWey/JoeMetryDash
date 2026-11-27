#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/binding/CurrencyRewardLayer.hpp>

using namespace geode::prelude;

class $modify(FakeRewardsLayer, PlayLayer) {
    struct Fields {
        bool deathShown = false;
        bool completeShown = false;
    };

    bool canFake() {
        return m_level
            && m_level->m_stars.value() == 0   // solo niveles unrated
            && !m_isPracticeMode
            && !m_isTestMode;      // ni con start pos
    }

    // Solo dibuja la animacion: no toca GameStatsManager ni el guardado
    void showFakeReward(int orbs, int stars, int moons) {
        auto win = CCDirector::get()->getWinSize();
        auto layer = CurrencyRewardLayer::create(
            orbs, stars, moons, 0,
            static_cast<CurrencySpriteType>(0), 0,
            static_cast<CurrencySpriteType>(0), 0,
            ccp(win.width / 2.f, win.height / 2.f),
            static_cast<CurrencyRewardType>(0),
            0.f, 1.f
        );
        if (!layer) return;

        // El juego cuenta desde (total - premio) hasta el total real.
        // Sumamos el premio para que se vea como si ganaras de verdad.
        layer->m_orbs += orbs;
        layer->m_stars += stars;
        layer->m_moons += moons;
        auto refresh = [](CCLabelBMFont* label, int value) {
            if (label) label->setString(std::to_string(value).c_str());
        };
        refresh(layer->m_orbsLabel, layer->m_orbs);
        refresh(layer->m_starsLabel, layer->m_stars);
        refresh(layer->m_moonsLabel, layer->m_moons);

        this->addChild(layer, 1000);
    }

    void destroyPlayer(PlayerObject* player, GameObject* object) {
        PlayLayer::destroyPlayer(player, object);

        // Si no murio de verdad (noclip, anticheat spike) no hacemos nada
        if (!player || !player->m_isDead || m_fields->deathShown) return;
        m_fields->deathShown = true;

        if (!this->canFake() || !Mod::get()->getSettingValue<bool>("death-orbs")) return;

        int orbs = static_cast<int>(Mod::get()->getSettingValue<int64_t>("orbs"));
        if (!m_level->isPlatformer()) {
            // Proporcional al porcentaje alcanzado
            orbs = orbs * this->getCurrentPercentInt() / 100;
        }
        if (orbs > 0) this->showFakeReward(orbs, 0, 0);
    }

    void levelComplete() {
        PlayLayer::levelComplete();

        if (m_fields->completeShown || !this->canFake()) return;
        m_fields->completeShown = true;

        int amount = static_cast<int>(Mod::get()->getSettingValue<int64_t>("stars"));
        if (m_level->isPlatformer()) {
            this->showFakeReward(0, 0, amount);
        } else {
            this->showFakeReward(0, amount, 0);
        }
    }

    void resetLevel() {
        PlayLayer::resetLevel();
        m_fields->deathShown = false;
        m_fields->completeShown = false;
    }
};
