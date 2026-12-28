// The page is drawn inside Kumori, which shows the pointer that belongs to what is under it.
(() => {
    let last = "";
    document.addEventListener("mouseover", e => {
        const set = getComputedStyle(e.target).cursor;
        const now = set === "auto" ? e.target.matches("input:not([type=checkbox]):not([type=radio]), textarea") ? "text" : "default" : set;
        if (now !== last) console.log("POINTER " + (last = now));
    }, { capture: true, passive: true });
})();
