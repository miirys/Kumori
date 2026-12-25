package app.kumori.remotetest

import java.net.ServerSocket
import kotlin.concurrent.thread

/** The log as plain text at http://<this box>:47822 while the app is open. */
class LogPage(private val text: () -> String) {
    @Volatile private var server: ServerSocket? = null
    @Volatile private var stopped = false

    fun start() = thread(isDaemon = true) {
        val socket = runCatching { ServerSocket(PORT) }.getOrNull() ?: return@thread
        server = socket
        if (stopped) socket.close()
        while (!stopped) runCatching {
            socket.accept().use { client ->
                client.soTimeout = 3000
                val request = client.getInputStream().bufferedReader()
                while (!request.readLine().isNullOrEmpty()) Unit
                val body = text().toByteArray()
                client.getOutputStream().run {
                    write("HTTP/1.1 200 OK\r\nContent-Type: text/plain; charset=utf-8\r\nContent-Length: ${body.size}\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n".toByteArray())
                    write(body)
                    flush()
                }
            }
        }
    }

    fun stop() {
        stopped = true
        runCatching { server?.close() }
    }

    companion object { const val PORT = 47822 }
}
