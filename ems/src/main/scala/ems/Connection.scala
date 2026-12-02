package ems

import java.io.{BufferedReader, InputStreamReader, PrintWriter}
import java.net.{Socket, SocketTimeoutException}

/** The executor only needs these two calls, so tests can swap in a fake engine. */
trait Connection:
  def send(line: String): Unit
  /** One line from the engine, or None if nothing arrived within the timeout. */
  def receive(timeoutMillis: Long): Option[String]

trait Clock:
  def nowMillis: Long

object SystemClock extends Clock:
  def nowMillis: Long = System.currentTimeMillis()

class SocketConnection(host: String, port: Int) extends Connection:
  private val socket = new Socket(host, port)
  socket.setTcpNoDelay(true)
  private val in = new BufferedReader(new InputStreamReader(socket.getInputStream))
  private val out = new PrintWriter(socket.getOutputStream, true)

  def send(line: String): Unit = out.println(line)

  def receive(timeoutMillis: Long): Option[String] =
    socket.setSoTimeout(math.max(1, timeoutMillis).toInt)
    try Option(in.readLine())
    catch case _: SocketTimeoutException => None

  def close(): Unit = socket.close()
