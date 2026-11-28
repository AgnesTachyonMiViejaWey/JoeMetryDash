#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/EndLevelLayer.hpp>
#include <Geode/binding/CurrencyRewardLayer.hpp>
#include <Geode/binding/GameStatsManager.hpp>
#include <Geode/binding/FMODAudioEngine.hpp>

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
    struct Fields {
        int orbs = 0;
        int stars = 0;
        int moons = 0;
    };

    // "+N" con su icono, igual que en un nivel con rate real
    void addRewardText(int amount, char const* frame, float y, float textScale, float iconScale) {
        auto win = CCDirector::get()->getWinSize();
        auto node = CCNode::create();
        // El nodo queda centrado en el icono
        node->setPosition({ win.width / 2.f + 138.f, win.height / 2.f + y });

        auto text = fmt::format("+{}", amount);
        auto label = CCLabelBMFont::create(text.c_str(), "bigFont.fnt");
        label->setAnchorPoint({ 1.f, .5f });
        label->setPosition({ -24.f, 0.f });
        label->setScale(textScale);
        node->addChild(label);

        if (auto icon = CCSprite::createWithSpriteFrameName(frame)) {
            icon->setScale(iconScale);
            node->addChild(icon);
        }

        m_mainLayer->addChild(node, 20);

        // Entra grande y transparente y cae a su sitio
        node->setScale(3.f);
        node->runAction(CCSequence::create(
            CCDelayTime::create(.8f),
            CCEaseIn::create(CCScaleTo::create(.2f, 1.f), 2.f),
            nullptr
        ));
        for (auto child : CCArrayExt<CCNode*>(node->getChildren())) {
            // CCLabelBMFont y CCSprite aceptan opacidad
            if (auto rgba = typeinfo_cast<CCRGBAProtocol*>(child)) {
                rgba->setOpacity(0);
                child->runAction(CCSequence::create(
                    CCDelayTime::create(.8f),
                    CCFadeTo::create(.2f, 255),
                    nullptr
                ));
            }
        }
    }

    // Destello redondo en el momento del golpe
    void addFlash(CCPoint position, float radius, ccColor4F color) {
        auto flash = CCDrawNode::create();
        flash->drawDot({ 0.f, 0.f }, radius, color);
        flash->setPosition(position);
        flash->setScale(.3f);
        this->addChild(flash, 90);
        flash->runAction(CCSequence::create(
            CCEaseOut::create(CCScaleTo::create(.25f, 1.f), 2.f),
            CCRemoveSelf::create(),
            nullptr
        ));
    }

    void customSetup() {
        EndLevelLayer::customSetup();

        auto play = static_cast<FakeRewardsLayer*>(m_playLayer);
        if (!play || !play->canFake()) return;

        int amount = play->m_fields->endStars;
        bool platformer = play->m_level->isPlatformer();
        m_fields->stars = platformer ? 0 : amount;
        m_fields->moons = platformer ? amount : 0;
        m_fields->orbs = play->m_fields->endOrbs;

        // Ya estaba todo reclamado: pantalla normal
        if (amount <= 0 && m_fields->orbs <= 0) return;

        if (amount > 0) {
            this->addRewardText(
                amount,
                platformer ? "GJ_bigMoon_001.png" : "GJ_bigStar_001.png",
                28.f, .7f, .75f
            );
        }
        if (m_fields->orbs > 0) {
            this->addRewardText(m_fields->orbs, "currencyOrbIcon_001.png", -12.f, .5f, 1.f);
        }

        this->runAction(CCSequence::create(
            CCDelayTime::create(1.f), // justo cuando cae el texto
            CCCallFunc::create(this, callfunc_selector(FakeEndLayer::showFakeCurrency)),
            nullptr
        ));
    }

    // Contadores arriba a la derecha y particulas. No toca el guardado
    void showFakeCurrency() {
        auto win = CCDirector::get()->getWinSize();
        auto origin = ccp(win.width / 2.f + 138.f, win.height / 2.f + 8.f);

        FMODAudioEngine::sharedEngine()->playEffect("highscoreGet02.ogg");
        this->addFlash(origin + ccp(0.f, 20.f), 45.f, { 1.f, .9f, .2f, .35f });
        if (m_fields->orbs > 0) {
            this->addFlash(origin - ccp(0.f, 20.f), 55.f, { .2f, .9f, 1.f, .3f });
        }

        // No tocar los campos internos de esta capa: causaba el crash
        auto layer = CurrencyRewardLayer::create(
            m_fields->orbs, m_fields->stars, m_fields->moons, 0,
            static_cast<CurrencySpriteType>(0), 0,
            static_cast<CurrencySpriteType>(0), 0,
            origin,
            static_cast<CurrencyRewardType>(0),
            0.f, 1.f
        );
        if (layer) this->addChild(layer, 100);
    }
};
