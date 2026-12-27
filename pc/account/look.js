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
        for (const e of document.querySelectorAll(".thirdparty-login-item .button-label:not(.seen)")) {
            const name = e.textContent.trim().match(/^Log [Ii]n [Ww]ith (.+)$/);
            e.classList.add("seen");
            if (!name) continue;
            e.dataset.name = name[1];
            e.classList.add("named");
        }
    }).observe(document, { childList: true, subtree: true });
})();
