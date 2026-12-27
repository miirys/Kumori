// Runs in NVIDIA's own playtime page. It waits until the page has signed itself in, asks the page's
// service for the sessions of up to a year the way the page does for one month, and says them. The
// token stays in here.
(() => {
    if (location.host !== "www.nvidia.com" || window !== window.top) return;
    const base = "https://api-prod.nvidia.com/gfn-paywall-api/api/v2/";
    let begun = false;
    const say = o => console.log("KUMORI " + JSON.stringify(o));
    async function read(token) {
        const ask = async (what, query) => {
            const r = await fetch(base + what + "?" + new URLSearchParams({ ...query, locale: "en-us" }), { headers: { idToken: token, "Content-Type": "application/json", Accept: "application/json" } });
            if (!r.ok) throw new Error(what + " " + r.status);
            return r.json();
        };
        try {
            const plan = await ask("subscriptions", {});
            const span = plan.timecapDetails || {};
            let from = new Date(span.spanStartDate || plan.subscriptionStartDate), to = new Date(span.spanEndDate || plan.nextBillingDate || Date.now());
            const all = [];
            for (let back = 0, empty = 0; back < 12 && empty < 2; ++back) {
                let found = [];
                try {
                    found = (await ask("userplaytime/sessionshistory", { subType: plan.productSubType, spanStartDate: from.toISOString(), spanEndDate: to.toISOString(), paginate: false })).sessionHistory || [];
                } catch (e) {
                    if (!back) throw e;
                    break; // the service keeps no more than this
                }
                for (const s of found) all.push({ gameTitle: s.gameTitle, sessionStartDate: s.sessionStartDate, totalPlaytime: s.totalPlaytime });
                empty = found.length ? 0 : empty + 1;
                to = from;
                from = new Date(from);
                from.setUTCMonth(from.getUTCMonth() - 1);
            }
            say({ state: "ok", sessionHistory: all });
        } catch (e) {
            say({ state: "error", why: String(e.message).slice(0, 80) });
        }
    }
    const set = XMLHttpRequest.prototype.setRequestHeader;
    XMLHttpRequest.prototype.setRequestHeader = function (name, value) {
        if (!begun && value && String(name).toLowerCase() === "idtoken") { begun = true; read(value); }
        return set.apply(this, arguments);
    };
})();
