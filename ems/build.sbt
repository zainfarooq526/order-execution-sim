ThisBuild / scalaVersion := "3.3.4"
ThisBuild / version := "0.1.0"

lazy val root = (project in file("."))
  .settings(
    name := "ems",
    libraryDependencies ++= Seq(
      "com.lihaoyi" %% "ujson" % "4.0.2",
      "org.scalameta" %% "munit" % "1.0.2" % Test
    ),
    Compile / mainClass := Some("ems.Main")
  )
