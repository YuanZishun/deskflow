/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

// Only used by the opt-in pairing channel. Deskflow's input transport uses OpenSSL.
#define MBEDTLS_KEY_EXCHANGE_ECJPAKE_ENABLED
