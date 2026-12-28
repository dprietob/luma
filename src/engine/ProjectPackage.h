// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#pragma once

// Paquete de proyecto (.lumapkg): el proyecto y todas sus pistas en un único
// archivo, para llevarlo a otro equipo.
//
// Es un tar POSIX (ustar con cabeceras pax para rutas largas y archivos de más
// de 8 GB), sin comprimir: el audio ya ocupa lo que ocupa y así cualquier
// gestor de archivos puede abrirlo. Dentro:
//
//   luma-package.json          manifiesto (formato, versión, nombre)
//   <Nombre>/<Nombre>.luma     el proyecto
//   <Nombre>/tracklist/…       las pistas del proyecto
//   <Nombre>/tracklist/externas/…  pistas que estaban fuera de la carpeta
//
// Las rutas a pistas de fuera de la carpeta del proyecto se reescriben para
// que apunten a su copia en tracklist/externas. Al importar se rechaza
// cualquier ruta absoluta, con «..» o fuera de la carpeta del proyecto.

#include <QString>

#include <functional>

namespace ProjectPackage {

inline constexpr char k_Extension[] = "lumapkg";

// Progreso: bytes hechos y total. Devolver false cancela la operación.
using Progress = std::function<bool(qint64 done, qint64 total)>;

// Escribe el paquete de un proyecto guardado (el .luma en disco).
bool write(const QString& projectFile, const QString& packageFile, QString* error,
           const Progress& progress = {});

// Extrae el paquete en destinationDir/<Nombre> y devuelve la ruta del .luma.
// Si esa carpeta ya existe usa <Nombre> (2), (3)…
bool read(const QString& packageFile, const QString& destinationDir, QString* projectFile,
          QString* error, const Progress& progress = {});

// Nombre del proyecto que contiene un paquete (vacío si no es válido).
QString projectName(const QString& packageFile);

} // namespace ProjectPackage
