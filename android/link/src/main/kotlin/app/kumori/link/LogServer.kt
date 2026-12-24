package app.kumori.link

import android.os.SystemClock
import java.io.BufferedReader
import java.io.InputStreamReader
import java.net.ServerSocket
import java.net.Socket
import java.net.URLDecoder
import java.util.concurrent.Semaphore

/**
 * A small web page with the log and a Copy button, at http://<this box>:47821 on any
 * device on the same network, and at http://localhost:47821 on the box itself.
 */
class LogServer(private val state: () -> String, private val header: () -> String) {
    companion object { const val PORT = 47821 }

    @Volatile private var server: ServerSocket? = null
    @Volatile private var stopped = false
    /** Page loads being answered. More than a few at once is not a person reading a log. */
    private val busy = Semaphore(8)

    fun start() {
        Thread({
            val s = open() ?: return@Thread
            LogBook.add("web", "log page on port $PORT")
            while (!stopped) {
                val c = try { s.accept() } catch (e: Exception) { break }
                if (!busy.tryAcquire()) { runCatching { c.close() }; continue }
                Thread({ try { serve(c) } finally { busy.release() } }, "web").apply { isDaemon = true; start() }
            }
            runCatching { s.close() }
        }, "web-accept").apply { isDaemon = true; start() }
    }

    /** The port can still be busy for a moment when the app is closed and opened again. */
    private fun open(): ServerSocket? {
        for (attempt in 1..5) {
            if (stopped) return null
            try {
                return ServerSocket(PORT).also { server = it; if (stopped) it.close() }
            } catch (e: Exception) {
                if (attempt == 5) LogBook.add("web", "log page failed to start: ${e.message}")
                else SystemClock.sleep(1000)
            }
        }
        return null
    }

    fun stop() {
        stopped = true
        runCatching { server?.close() }
    }

    private fun serve(c: Socket) {
        c.use { runCatching {
            c.soTimeout = 5000
            val r = BufferedReader(InputStreamReader(c.getInputStream()))
            val line = r.readLine() ?: return
            while (true) { val h = r.readLine() ?: break; if (h.isEmpty()) break }
            val parts = line.split(" ")
            val method = parts.getOrNull(0) ?: "GET"
            val target = parts.getOrNull(1) ?: "/"
            val path = target.substringBefore('?')
            val query = target.substringAfter('?', "").split('&').filter { it.contains('=') }
                .associate { it.substringBefore('=') to URLDecoder.decode(it.substringAfter('='), "UTF-8") }
            when (path) {
                "/" -> reply(c, "text/html; charset=utf-8", PAGE)
                "/log.txt" -> reply(c, "text/plain; charset=utf-8", header() + "\n\n" + LogBook.text() + "\n", download = query["download"] != null)
                "/tail" -> {
                    val (total, lines) = LogBook.since(query["from"]?.toLongOrNull() ?: 0)
                    reply(c, "text/plain; charset=utf-8", "$total\n" + lines.joinToString("\n"))
                }
                "/state.json" -> reply(c, "application/json", state())
                "/clear" -> if (method == "POST") { LogBook.clear(); reply(c, "text/plain", "ok") } else reply(c, "text/plain", "POST only", 405)
                else -> reply(c, "text/plain", "not found", 404)
            }
        } }
    }

    private fun reply(c: Socket, type: String, body: String, code: Int = 200, download: Boolean = false) {
        val bytes = body.toByteArray()
        val status = when (code) { 200 -> "OK"; 404 -> "Not Found"; else -> "Method Not Allowed" }
        val head = buildString {
            append("HTTP/1.1 $code $status\r\n")
            append("Content-Type: $type\r\n")
            append("Content-Length: ${bytes.size}\r\n")
            append("Cache-Control: no-store\r\n")
            if (download) append("Content-Disposition: attachment; filename=\"kumori-link-log.txt\"\r\n")
            append("Connection: close\r\n\r\n")
        }
        val o = c.getOutputStream()
        o.write(head.toByteArray())
        o.write(bytes)
        o.flush()
    }
}

private val PAGE = """<!doctype html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Kumori Link log</title>
<style>
:root{color-scheme:dark;--panel:#1c1c1e;--dim:#9a9a9a}
*{box-sizing:border-box}
body{margin:0;background:#000;color:#fff;font:500 15px/1.45 system-ui,-apple-system,Segoe UI,Roboto,sans-serif}
header{position:sticky;top:0;background:#000;padding:16px 24px;display:flex;flex-wrap:wrap;gap:10px;align-items:center}
h1{font-size:20px;margin:0 14px 0 0;font-weight:600}
h2{font-size:15px;margin:0 0 8px;font-weight:600}
button,a.btn{background:var(--panel);color:#fff;border:0;border-radius:10px;padding:9px 16px;font:inherit;cursor:pointer;text-decoration:none}
button:hover,a.btn:hover,button:focus-visible,a.btn:focus-visible{background:#fff;color:#121212;outline:0}
label{color:var(--dim);display:flex;gap:8px;align-items:center;margin-left:6px}
input{accent-color:#fff}
#msg{color:var(--dim)}
main{padding:8px 24px 24px;display:grid;gap:24px}
pre{margin:0;font:13px/1.5 ui-monospace,SFMono-Regular,Menlo,Consolas,monospace;white-space:pre-wrap;word-break:break-word}
#log{height:60vh;overflow:auto}
</style></head><body>
<header>
<h1>Kumori Link</h1>
<button id="copy">Copy log</button>
<a class="btn" href="/log.txt?download=1">Download</a>
<button id="clear">Clear</button>
<label><input type="checkbox" id="follow" checked> Live</label>
<span id="msg" role="status"></span>
</header>
<main>
<section><h2>Now</h2><pre id="state"></pre></section>
<section><h2>Log</h2><pre id="log" tabindex="0"></pre></section>
</main>
<textarea id="buf" style="position:fixed;left:-9999px;top:0" readonly tabindex="-1" aria-hidden="true"></textarea>
<script>
const el=id=>document.getElementById(id),log=el('log'),msg=el('msg'),follow=el('follow');
let from=0,size=0,said=0;
function say(t){msg.textContent=t;clearTimeout(said);said=setTimeout(()=>{msg.textContent=''},2500)}
function empty(){log.textContent='';size=0}
async function tail(){
  const t=await(await fetch('/tail?from='+from)).text(),i=t.indexOf('\n'),n=+t.slice(0,i),body=t.slice(i+1);
  // Fewer lines than last time: the app was started again.
  if(n<from)empty();
  from=n;
  if(!body)return;
  const atEnd=log.scrollTop+log.clientHeight>=log.scrollHeight-20;
  log.append(body+'\n');size+=body.length+1;
  while(size>800000&&log.childNodes.length>1){size-=log.firstChild.length;log.firstChild.remove()}
  if(atEnd)log.scrollTop=log.scrollHeight;
}
async function state(){el('state').textContent=JSON.stringify(await(await fetch('/state.json')).json(),null,2)}
// One request at a time: on a slow network two would fetch the same lines twice.
async function loop(){
  if(follow.checked&&!document.hidden){try{await tail();await state()}catch(e){el('state').textContent='No answer from the box.'}}
  setTimeout(loop,600);
}
el('copy').onclick=async()=>{
  let text;
  try{text=await(await fetch('/log.txt')).text()}catch(e){say('No answer from the box');return}
  // The page is plain http on the local network, where the clipboard API is often blocked.
  try{if(navigator.clipboard&&window.isSecureContext){await navigator.clipboard.writeText(text);say('Copied');return}}catch(e){}
  const b=el('buf');b.value=text;b.focus();b.select();b.setSelectionRange(0,text.length);
  const ok=document.execCommand('copy');b.value='';el('copy').focus();
  say(ok?'Copied':'Copy is blocked here. Use Download.')
};
el('clear').onclick=async()=>{try{await fetch('/clear',{method:'POST'});empty();say('Cleared')}catch(e){say('No answer from the box')}};
loop();
</script></body></html>
"""
