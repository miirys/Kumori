// ==UserScript==
// @match https://login.nvidia.com/*
// @match https://login.nvgs.nvidia.com/*
// @match https://accounts.google.com/*
// ==/UserScript==
(() => { const s = new CSSStyleSheet(); s.replaceSync(location.host === "accounts.google.com" ? "html, body, body > div, body > div > div:first-child:not([role]) { background-color: #080808 !important; }" : CSS_TEXT); document.adoptedStyleSheets = [...document.adoptedStyleSheets, s]; })();
