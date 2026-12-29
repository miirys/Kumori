// ==UserScript==
// @match https://login.nvidia.com/*
// @match https://login.nvgs.nvidia.com/*
// ==/UserScript==
(() => {
    const s = new CSSStyleSheet();
    s.replaceSync(CSS_TEXT);
    document.adoptedStyleSheets = [...document.adoptedStyleSheets, s];
    // "Log In With Google" is Google here, under "or".
    new MutationObserver(() => {
        // Without this NVIDIA forgets them soon. Once, so whoever unticks it is left alone.
        for (const e of document.querySelectorAll("input[type=checkbox]")) {
            if (sessionStorage.getItem("kumori-stay") || !/^\s*(stay|keep me) (logged|signed) in\b/i.test(e.labels?.[0]?.textContent ?? "")) continue;
            sessionStorage.setItem("kumori-stay", "seen");
            if (!e.checked) e.click();
        }
        for (const e of document.querySelectorAll(".thirdparty-login-item .button-label:not(.seen)")) {
            const name = e.textContent.trim().match(/^Log [Ii]n [Ww]ith (.+)$/);
            e.classList.add("seen");
            if (!name) continue;
            e.dataset.name = name[1];
            e.classList.add("named");
        }
    }).observe(document, { childList: true, subtree: true });
    // Where the page is, only while it moves. A bar of its own would push the page aside.
    let bar, rest;
    addEventListener("scroll", () => {
        const e = document.scrollingElement, room = e.scrollHeight - innerHeight;
        if (room < 1) return;
        if (!bar?.isConnected) { bar = document.createElement("div"); bar.id = "kumori-bar"; document.body.append(bar); }
        const height = Math.max(40, innerHeight * innerHeight / e.scrollHeight);
        bar.style.height = height + "px";
        bar.style.transform = `translateY(${e.scrollTop / room * (innerHeight - height)}px)`;
        bar.classList.add("moving");
        clearTimeout(rest);
        rest = setTimeout(() => bar.classList.remove("moving"), 900);
    }, { passive: true });
})();
