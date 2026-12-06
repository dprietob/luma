// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#pragma once

// Cola de un productor y un consumidor, sin bloqueos ni reservas de memoria.
//
// El productor es el hilo de control (la interfaz); el consumidor, el hilo de
// audio. Capacidad fija (potencia de dos) decidida en compilación: push() y
// pop() nunca reservan memoria ni esperan, así que pop() es seguro dentro del
// callback de tiempo real. Si la cola está llena, push() devuelve false.
//
// El consumidor puede cambiar de hilo (ruta principal o AUX) siempre que la
// exclusión entre ellos tenga su propio orden adquirir/liberar, como hace el
// indicador `rendering` de cada voz.

#include <array>
#include <atomic>
#include <cstddef>
#include <type_traits>

namespace rt {

template <typename T, std::size_t Capacity> class SpscQueue
{
    static_assert(Capacity >= 2 && (Capacity & (Capacity - 1)) == 0,
                  "Capacity must be a power of two");
    static_assert(std::is_trivially_copyable_v<T>, "T must be trivially copyable");

public:
    bool push(const T& item)
    {
        const std::size_t head = m_head.load(std::memory_order_relaxed);
        const std::size_t next = (head + 1) & (Capacity - 1);
        if (next == m_tail.load(std::memory_order_acquire)) return false;
        m_items[head] = item;
        m_head.store(next, std::memory_order_release);
        return true;
    }

    bool pop(T& out)
    {
        const std::size_t tail = m_tail.load(std::memory_order_relaxed);
        if (tail == m_head.load(std::memory_order_acquire)) return false;
        out = m_items[tail];
        m_tail.store((tail + 1) & (Capacity - 1), std::memory_order_release);
        return true;
    }

    [[nodiscard]] bool empty() const
    {
        return m_tail.load(std::memory_order_acquire) == m_head.load(std::memory_order_acquire);
    }

private:
    std::array<T, Capacity> m_items {};
    alignas(64) std::atomic<std::size_t> m_head { 0 };
    alignas(64) std::atomic<std::size_t> m_tail { 0 };
};

}
