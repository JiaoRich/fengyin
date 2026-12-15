#pragma once

#include <juce_gui_extra/juce_gui_extra.h>
#include <functional>
#if JUCE_WINDOWS
 #include "VlcWebViewClipping.h"
#endif

namespace fengyin::score_demo {
using juce::String;
using juce::var;

inline var object(std::initializer_list<std::pair<const char*, var>> fields)
{
    auto result = std::make_unique<juce::DynamicObject>();
    for (const auto& [name, value] : fields)
        result->setProperty(juce::Identifier(name), value);
    return var(result.release());
}

inline String loginUrl(const String& source)
{
    if (source == "bili") return "https://passport.bilibili.com/login";
    if (source == "douyin") return "https://www.douyin.com/";
    return {};
}

inline String siteSearchUrl(const String& source, const String& text)
{
    const auto query = text.trim().substring(0, 60);
    if (query.isEmpty()) return {};
    if (source == "bili")
        return juce::URL("https://search.bilibili.com/video")
            .withParameter("keyword", query + String::fromUTF8(" 动态谱")).toString(true);
    if (source == "douyin")
        return "https://www.douyin.com/search/"
            + juce::URL::addEscapeChars(query + String::fromUTF8("动态谱"), true) + "?type=general";
    return {};
}

inline bool isOfficialPage(const String& url)
{
    if (url == "about:blank") return true;
    if (!url.startsWithIgnoreCase("https://")) return false;
    const auto host = juce::URL(url).getDomain();
    return host == "bilibili.com" || host.endsWith(".bilibili.com")
        || host == "douyin.com" || host.endsWith(".douyin.com");
}

inline String officialPlayerFor(const String& address)
{
    const juce::URL url(address);
    const auto queryValue = [&url](const String& key)
    {
        const auto index = url.getParameterNames().indexOf(key);
        return index < 0 ? String() : url.getParameterValues()[index];
    };
    const auto videoId = address.fromFirstOccurrenceOf("/video/", false, false)
        .upToFirstOccurrenceOf("?", false, false).upToFirstOccurrenceOf("/", false, false);
    const auto host = url.getDomain();
    if (address.startsWithIgnoreCase("https://") && host == "www.bilibili.com")
    {
        juce::StringArray parts;
        parts.addTokens(url.getSubPath(), "/", "");
        parts.removeEmptyStrings();
        const bool ordinaryPath = parts.size() == 2 && parts[0] == "video";
        const bool localizedPath = parts.size() == 3 && parts[1] == "video"
            && (parts[0] == "zh-Hans" || parts[0] == "zh-Hant" || parts[0] == "en");
        if ((!ordinaryPath && !localizedPath) || videoId.length() != 12 || !videoId.startsWith("BV")
            || !videoId.containsOnly("0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ"))
            return {};

        auto player = juce::URL("https://player.bilibili.com/player.html")
            .withParameter("bvid", videoId).withParameter("autoplay", "1")
            .withParameter("muted", "0").withParameter("danmaku", "0");
        const auto part = queryValue("p");
        if (part.isNotEmpty() && part.length() <= 4 && part.containsOnly("0123456789"))
            player = player.withParameter("p", part);
        return player.toString(true);
    }
    if (address.startsWith("https://www.douyin.com/video/")
        || address.startsWith("https://www.douyin.com/search/"))
    {
        const auto id = address.startsWith("https://www.douyin.com/video/") ? videoId : queryValue("modal_id");
        if (id.length() >= 17 && id.length() <= 22 && id.containsOnly("0123456789"))
            return "https://open.douyin.com/player/video?autoplay=1&vid=" + id;
    }
    return {};
}

inline constexpr auto douyinPlayerLayout = R"JS(
    (() => {
        if (location.hostname !== 'open.douyin.com' || location.pathname !== '/player/video') return;
        const css = document.createElement('style');
        css.textContent = `
            html, body, #root {
                width: 100%;
                height: 100%;
                margin: 0;
                overflow: hidden;
                background: #101216;
            }
            #root :is(.container-pc, .container-mobile, #mse, #mse.xgplayer, #mse .xgplayer) {
                width: 100% !important;
                height: 100% !important;
                min-width: 0 !important;
                min-height: 0 !important;
                max-width: none !important;
                max-height: none !important;
                margin: 0 !important;
                padding: 0 !important;
            }
            #mse video {
                width: 100% !important;
                height: 100% !important;
                object-fit: contain !important;
                object-position: center !important;
            }
        `;
        if (document.documentElement) document.documentElement.append(css);
        else document.addEventListener('DOMContentLoaded', () => document.documentElement.append(css), {once:true});
    })()
)JS";

inline constexpr auto bilibiliResultClick = R"JS(
    (() => {
        if (location.hostname !== 'search.bilibili.com' || window !== window.top) return;
        window.addEventListener('click', event => {
            if (!event.isTrusted || event.button !== 0 || event.ctrlKey || event.metaKey
                || event.shiftKey || event.altKey || event.defaultPrevented) return;
            const link = event.target instanceof Element ? event.target.closest('a[href]') : null;
            if (!link) return;
            const url = new URL(link.href);
            if (url.origin !== 'https://www.bilibili.com'
                || !/^\/(?:(?:zh-Hans|zh-Hant|en)\/)?video\/BV[A-Za-z0-9]{10}\/?$/.test(url.pathname)) return;
            // Route ordinary result clicks through the native navigation
            // callback, even when the site's handler uses a script popup.
            event.preventDefault();
            event.stopImmediatePropagation();
            location.assign(url.href);
        }, true);
    })();
)JS";

inline constexpr auto douyinSearchState = R"JS(
    (() => {
        if (location.hostname !== 'www.douyin.com' || !location.pathname.startsWith('/search/')) return;
        let beforeClick;
        window.addEventListener('click', () => {
            const url = new URL(location.href);
            if (url.searchParams.has('modal_id')) return;
            beforeClick = {url:url.href, length:history.length, state:history.state};
        }, true);

        window.fengyinCloseScorePreview = () => {
            const url = new URL(location.href);
            if (!url.searchParams.has('modal_id')) return;
            document.querySelectorAll('video').forEach(video => video.pause());
            url.searchParams.delete('modal_id');
            if (beforeClick && new URL(beforeClick.url).pathname === url.pathname) {
                const previous = window.navigation?.entries()[(window.navigation.currentEntry?.index ?? 0) - 1];
                if (previous ? previous.sameDocument && previous.url === beforeClick.url
                             : history.length === beforeClick.length + 1) {
                    history.back();
                    return;
                }
                history.replaceState(beforeClick.state, '', beforeClick.url);
            } else {
                history.replaceState(history.state, '', url.href);
            }
            window.dispatchEvent(new PopStateEvent('popstate', {state:history.state}));
        };
    })()
)JS";

inline constexpr auto inspectScorePage = R"JS(
    (search => {
        const host = location.hostname;
        const douyin = host === 'www.douyin.com' || host === 'open.douyin.com';
        if (!douyin && host !== 'search.bilibili.com') return '';
        if (/验证码|安全验证|captcha/iu.test(document.title)) return 'verification';
        if (douyin) {
            // Only inspect the outside of the official widget. Its iframe and
            // interactions stay in the original browser and site session.
            const widgets = document.querySelectorAll(
                'iframe[src^="https://rmc.bytedance.com/verifycenter/captcha/v2"],'
                + '#captcha-verify-container, #captcha_container, .captcha-verify-container, #secsdk-captcha-drag-wrapper');
            for (const widget of widgets) {
                if (widget.checkVisibility?.({opacityProperty:true, visibilityProperty:true}) === false) continue;
                const {width,height} = widget.getBoundingClientRect();
                if (width >= 120 && height >= 120 && getComputedStyle(widget).visibility === 'visible')
                    return 'verification';
            }
        }
        if (!search || host !== 'www.douyin.com' || !location.pathname.startsWith('/search/')) return '';
        if (new URL(location.href).searchParams.has('modal_id')) return location.href;
        return !document.title && !document.querySelector('a[href*="/video/"], [data-e2e="search-result"]')
            ? 'incomplete' : '';
    })
)JS";

inline constexpr auto fitDouyinPage = R"JS(
    (enabled => {
        if (!['www.douyin.com','open.douyin.com'].includes(location.hostname)) return;
        const id = 'fengyin-page-fit';
        const installed = document.getElementById(id);
        if (!enabled) {
            installed?.fengyinFitResize?.abort();
            installed?.remove();
            return;
        }
        if (installed) {
            installed.fengyinFit();
            return;
        }
        const style = document.createElement('style');
        style.id = id;
        const lifecycle = new AbortController();
        const frameSelector = 'iframe[src^="https://rmc.bytedance.com/verifycenter/captcha/v2"]';
        function fit() {
            const frame = document.querySelector(frameSelector);
            const width = frame?.offsetWidth || 640;
            const height = frame?.offsetHeight || 760;
            const scale = Math.max(.3, Math.min(1, (innerWidth - 16) / width, (innerHeight - 16) / height));
            // Transform the outer iframe as one surface. Page zoom can shrink
            // the iframe's viewport while leaving its inner controls clipped.
            style.textContent = scale >= 1 ? '' : frame
                ? `${frameSelector} { position: fixed !important; inset: 50% auto auto 50% !important;
                    margin: 0 !important; transform-origin: center !important;
                    transform: translate(-50%, -50%) scale(${scale.toFixed(3)}) !important; }`
                : `:root { zoom: ${scale.toFixed(3)} !important; }`;
        }
        style.fengyinFit = fit;
        style.fengyinFitResize = lifecycle;
        window.addEventListener('resize', fit, {signal:lifecycle.signal});
        document.documentElement.append(style);
        fit();
    })
)JS";

class Browser final : public juce::WebBrowserComponent, private juce::Timer
{
public:
    using Event = std::function<void(const String&, const var&)>;

    using PlaySelection = std::function<void(const String&, int)>;

    explicit Browser(Event callback, PlaySelection selection = {})
        : juce::WebBrowserComponent(makeOptions()), report(std::move(callback)), playSelection(std::move(selection)) {}

    void open(const String& url, bool search, int request, bool playback = false)
    {
        activeRequest = request;
        searchSession = search;
        playbackSession = playback;
        lastSearchModal.clear();
        allowDouyinVerification = url.startsWith("https://www.douyin.com/")
            || url.startsWith("https://open.douyin.com/");
        failedToLoad = false;
        navigate(url);
    }

    void raiseNativeHost()
    {
       #if JUCE_WINDOWS
        // The two WebView2 controllers are sibling HWNDs. Component::toFront
        // changes JUCE's order but cannot raise the controller's native window.
        if (!isShowing() || getPeer() == nullptr) return;
        const auto parent = static_cast<HWND>(getPeer()->getNativeHandle());
        if (const auto host = fengyin::nativeWebViewHost(*this, parent))
            SetWindowPos(host, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
       #endif
    }

    void clear()
    {
        ++generation;
        activeRequest = 0;
        navigationPending = false;
        redirectPending = false;
        searchSession = false;
        playbackSession = false;
        playingPage = false;
        allowDouyinVerification = false;
        watchSearchPage = false;
        watchDouyinPage = false;
        lastSearchModal.clear();
        stopTimer();
        setVisible(false);
        stop();
        goToURL("about:blank");
    }

    bool pageAboutToLoad(const String& url) override
    {
        if (isOfficialPage(url))
        {
            if (activeRequest != 0 && url != "about:blank")
            {
                juce::Logger::writeToLog("Online score navigation " + juce::String(activeRequest)
                    + " host=" + juce::URL(url).getDomain());
                if (navigationPending && !navigationStarted)
                {
                    navigationStarted = true;
                    report("onlineScoreNavigation", object({{"request", activeRequest}}));
                }
            }
            const auto player = searchSession ? officialPlayerFor(url) : String();
            if (player.isEmpty() || !playSelection) return true;
            openSelectedVideo(player);
            return false;
        }
        // The official page renders its verification widget in a ByteDance iframe.
        constexpr auto verification = "https://rmc.bytedance.com/verifycenter/captcha/v2";
        return allowDouyinVerification && (url == verification || url.startsWith(String(verification) + "?"));
    }
    bool hasLoadError() const { return failedToLoad; }

    void setPageFit(bool fit)
    {
        if (fit == fitPage) return;
        fitPage = fit;
        applyPageFit();
    }

    void newWindowAttemptingToLoad(const String& url) override
    {
        if (!isOfficialPage(url)) return;
        const auto player = searchSession ? officialPlayerFor(url) : String();
        if (playSelection && player.isNotEmpty())
            openSelectedVideo(player);
        else
            navigate(url);
    }

    void showPreservedResults()
    {
        if (!searchSession || activeRequest == 0) return;
        juce::Logger::writeToLog("Online score restored results " + juce::String(activeRequest));
        report("onlineScorePage", object({{"request", activeRequest}, {"ready", true}, {"playing", false},
                                          {"verification", verificationPage}, {"incomplete", incompletePage}}));
    }

    void pageFinishedLoading(const String& url) override
    {
        if (activeRequest == 0 || redirectPending || url == "about:blank" || !isOfficialPage(url))
            return;

        navigationPending = false;
        failedToLoad = false;
        raiseNativeHost();
        const bool douyinSearch = url.startsWith("https://www.douyin.com/search/");
        const bool resultPage = url.startsWith("https://search.bilibili.com/") || douyinSearch;
        playingPage = playbackSession && (url.startsWith("https://player.bilibili.com/player.html")
            || url.startsWith("https://open.douyin.com/player/video"));
        watchSearchPage = searchSession && douyinSearch;
        watchDouyinPage = allowDouyinVerification;
        if (fitPage) applyPageFit();
        juce::Logger::writeToLog("Online score document " + juce::String(activeRequest)
            + " host=" + juce::URL(url).getDomain());
        verificationPage = false;
        incompletePage = false;
        incompleteChecks = 0;
        updatePlaybackTimer();
        report("onlineScorePage", object({{"request", activeRequest}, {"ready", true}, {"playing", playbackSession},
                                           {"verification", false}}));
        if (playingPage)
            startPlayerWhenReady(generation, 0);
        else if (searchSession && resultPage)
        {
            if (!douyinSearch) timerCallback();
            focusResults(generation, 0);
        }
    }

    bool pageLoadHadNetworkError(const String& error) override
    {
       #if JUCE_WINDOWS
        // WebView2 also reports ConnectionAborted for a request that the new
        // navigation replaced. JUCE's callback supplies no navigation ID.
        // Give the current navigation its completion or its own deadline.
        if (error == "Error code: 9") return false;
       #endif
        if (activeRequest != 0 && !redirectPending)
            fail(error, String::fromUTF8("页面暂时打不开，请重试。"));
        return false;
    }

private:
    void openSelectedVideo(const String& player)
    {
        if (redirectPending || activeRequest == 0) return;
        redirectPending = true;
        const auto token = generation;
        const auto safe = juce::Component::SafePointer<Browser>(this);
        juce::MessageManager::callAsync([safe, token, player]
        {
            if (safe == nullptr || safe->generation != token || !safe->searchSession) return;
            safe->redirectPending = false;
            if (safe->watchSearchPage)
                safe->evaluateJavascript("window.fengyinCloseScorePreview?.()");
            safe->playSelection(player, safe->activeRequest);
        });
    }

    void fail(const String& error, const String& message)
    {
        navigationPending = false;
        failedToLoad = true;
        watchSearchPage = false;
        watchDouyinPage = false;
        stopTimer();
        setVisible(false);
        juce::Logger::writeToLog("Online score failure " + juce::String(activeRequest) + " " + error);
        report("onlineScorePage", object({{"request", activeRequest}, {"ready", false},
                                          {"playing", playbackSession}, {"verification", false}, {"message", message}}));
    }

    void visibilityChanged() override
    {
        juce::WebBrowserComponent::visibilityChanged();
        raiseNativeHost();
        updatePlaybackTimer();
    }

    void updatePlaybackTimer()
    {
        if (watchDouyinPage && isShowing()) startTimer(watchSearchPage ? 650 : 1000);
        else stopTimer();
    }

    void timerCallback() override
    {
        if (playbackCheckInFlight) return;
        playbackCheckInFlight = true;
        const auto token = generation;
        const auto safe = juce::Component::SafePointer<Browser>(this);
        evaluateJavascript(String(inspectScorePage) + (watchSearchPage ? "(true)" : "(false)"),
            [safe, token](EvaluationResult result)
            {
                if (safe == nullptr || token != safe->generation) return;
                safe->playbackCheckInFlight = false;
                if (!safe->isShowing()) return;
                const auto* state = result.getResult();
                if (state == nullptr) return;
                const auto response = state->toString();
                const bool verification = response == "verification";
                const auto player = safe->watchSearchPage ? officialPlayerFor(response) : String();
                if (player.isNotEmpty())
                {
                    if (response != safe->lastSearchModal)
                    {
                        safe->lastSearchModal = response;
                        safe->openSelectedVideo(player);
                    }
                    return;
                }
                safe->lastSearchModal.clear();
                safe->incompleteChecks = response == "incomplete" ? safe->incompleteChecks + 1 : 0;
                const bool incomplete = safe->incompleteChecks >= 16;
                if (verification == safe->verificationPage && incomplete == safe->incompletePage) return;
                safe->verificationPage = verification;
                safe->incompletePage = incomplete;
                if (verification && safe->fitPage) safe->applyPageFit();
                if (verification || incomplete) juce::Logger::writeToLog(
                    "Online score page " + juce::String(safe->activeRequest)
                    + (verification ? " requires site verification" : " remains incomplete"));
                safe->report("onlineScorePage", object({{"request", safe->activeRequest}, {"ready", true}, {"verification", verification},
                                                       {"incomplete", incomplete}}));
            });
    }

    void applyPageFit()
    {
        evaluateJavascript(String(fitDouyinPage) + (fitPage ? "(true)" : "(false)"));
    }

    static Options makeOptions()
    {
        const auto profile = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
            .getChildFile("FengYin").getChildFile("online-score-demo-profile");
        const auto options = Options{}.withBackend(Options::Backend::webview2)
            .withWinWebView2Options(Options::WinWebView2{}.withUserDataFolder(profile))
            .withKeepPageLoadedWhenBrowserIsHidden()
            .withUserScript(bilibiliResultClick)
            .withUserScript(douyinPlayerLayout)
            .withUserScript(douyinSearchState);
       #if JUCE_MAC
        // The embedded WebKit view has no Safari version marker by default.
        // The video search page uses that marker to recognise the browser engine.
        return options.withUserAgent("Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) "
                                     "AppleWebKit/605.1.15 (KHTML, like Gecko) Version/26.5 Safari/605.1.15");
       #else
        return options;
       #endif
    }

    void navigate(const String& url)
    {
        const auto token = ++generation;
        redirectPending = false;
        navigationPending = true;
        navigationStarted = false;
        failedToLoad = false;
        playbackCheckInFlight = false;
        watchSearchPage = false;
        watchDouyinPage = false;
        verificationPage = false;
        stopTimer();
        const auto safe = juce::Component::SafePointer<Browser>(this);
        juce::Timer::callAfterDelay(16000, [safe, token]
        {
            if (safe == nullptr || safe->generation != token || !safe->navigationPending) return;
            if (safe->navigationStarted)
                safe->fail("site navigation timed out", String::fromUTF8("网站加载超时，请重试。"));
            else
                safe->fail("embedded browser did not start navigation",
                           String::fromUTF8("内嵌网页启动超时，请重试。"));
        });
       #if JUCE_MAC
        // JUCE's macOS request constructor escapes an already escaped URL.
        navigateOnMac(url, token, 0);
       #else
        goToURL(url);
       #endif
    }

   #if JUCE_MAC
    void navigateOnMac(const String& url, int token, int attempt)
    {
        if (token != generation) return;
        const auto safe = juce::Component::SafePointer<Browser>(this);
        const auto address = juce::JSON::toString(var(url), true);
        evaluateJavascript("location.replace(" + address + "); true;", [safe, url, token, attempt](EvaluationResult result)
        {
            if (safe == nullptr || token != safe->generation) return;
            if (result.getResult() != nullptr) return;
            if (attempt == 5)
            {
                safe->pageLoadHadNetworkError({});
                return;
            }
            juce::Timer::callAfterDelay(150, [safe, url, token, attempt]
            {
                if (safe != nullptr) safe->navigateOnMac(url, token, attempt + 1);
            });
        });
    }
   #endif

    void focusResults(int token, int attempt)
    {
        if (token != generation || attempt >= 12) return;
        const auto safe = juce::Component::SafePointer<Browser>(this);
        evaluateJavascript(R"JS(
            (() => {
                const bili = location.hostname === 'search.bilibili.com';
                if (!bili && (location.hostname !== 'www.douyin.com' || window.scrollY > 24)) return true;
                const selector = bili ? 'main a[href*="/video/BV"], a[href*="/video/BV"]'
                    : 'a[href*="/video/"], a[href*="modal_id="], [data-e2e="search-result"]';
                const card = [...document.querySelectorAll(selector)].find(element => {
                    const bounds = element.getBoundingClientRect();
                    return bounds.width >= 86 && bounds.height >= 46 && bounds.top >= 72
                        && bounds.left < innerWidth && bounds.right > 0;
                });
                if (!card) return false;
                const scrollers = [];
                for (let parent = card.parentElement; parent; parent = parent.parentElement)
                    if (parent !== document.scrollingElement && parent.scrollHeight > parent.clientHeight + 12
                        && /auto|scroll/.test(getComputedStyle(parent).overflowY))
                        scrollers.push(parent);
                if (window.scrollY <= 24 && !scrollers.some(parent => parent.scrollTop > 24)) {
                    const offset = card.getBoundingClientRect().top - 104;
                    if (offset > 0) (bili ? window : scrollers[0] || window)
                        .scrollBy({top:offset, behavior:'instant'});
                }
                return bili ? 'bili-results' : true;
            })()
        )JS", [safe, token, attempt](EvaluationResult result)
        {
            if (safe == nullptr || token != safe->generation) return;
            if (auto* value = result.getResult(); value != nullptr)
            {
                if (value->toString() == "bili-results")
                {
                    juce::Logger::writeToLog("Online score visible Bilibili results " + juce::String(safe->activeRequest));
                    return;
                }
                if (static_cast<bool>(*value)) return;
            }
            juce::Timer::callAfterDelay(350, [safe, token, attempt]
            {
                if (safe != nullptr) safe->focusResults(token, attempt + 1);
            });
        });
    }

    void startPlayerWhenReady(int token, int attempt)
    {
        if (token != generation || !playingPage || attempt >= 12) return;
        const auto safe = juce::Component::SafePointer<Browser>(this);
        evaluateJavascript(R"JS(
            (() => {
                const video = document.querySelector('video');
                if (!video || video.readyState < 2) return false;
                if (video.paused) video.play().catch(()=>{});
                return true;
            })()
        )JS", [safe, token, attempt](EvaluationResult result)
        {
            if (safe == nullptr || token != safe->generation) return;
            const auto* value = result.getResult();
            if (value != nullptr && static_cast<bool>(*value)) return;
            juce::Timer::callAfterDelay(350, [safe, token, attempt]
            {
                if (safe != nullptr) safe->startPlayerWhenReady(token, attempt + 1);
            });
        });
    }

    Event report;
    PlaySelection playSelection;
    String lastSearchModal;
    int generation = 0;
    int activeRequest = 0;
    bool navigationPending = false;
    bool navigationStarted = false;
    bool redirectPending = false;
    bool searchSession = false;
    bool playbackSession = false;
    bool allowDouyinVerification = false;
    bool playingPage = false;
    bool watchSearchPage = false;
    bool watchDouyinPage = false;
    bool fitPage = false;
    bool verificationPage = false;
    bool incompletePage = false;
    int incompleteChecks = 0;
    bool playbackCheckInFlight = false;
    bool failedToLoad = false;
};
}
