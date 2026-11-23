/* -*- Mode: C++; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4 -*- */
/*
 * This file is part of the LibreOffice project.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/.
 */

#pragma once

#include "scdllapi.h"

class ScDocument;
class ScColumn;

namespace sc
{
/**
 * Temporarily switch on/off auto calculation mode.
 */
class SC_DLLPUBLIC AutoCalcSwitch
{
    ScDocument& mrDoc;
    bool mbOldValue;

    AutoCalcSwitch(AutoCalcSwitch const&) = delete;
    AutoCalcSwitch(AutoCalcSwitch&&) = delete;
    AutoCalcSwitch& operator=(AutoCalcSwitch const&) = delete;
    AutoCalcSwitch& operator=(AutoCalcSwitch&&) = delete;

public:
    AutoCalcSwitch(ScDocument& rDoc, bool bAutoCalc);
    ~AutoCalcSwitch();
};

/**
 * For a run of structural changes (deleting many separate spans of rows): the
 * formula cells stop listening once at the start and start again once at the
 * end, instead of every change ending and restarting the listening of all the
 * formulas it moves. Automatic calculation is off meanwhile, as no formula
 * may be interpreted while nothing listens. At the end all formulas are made
 * dirty: the ones that changed during the pause could not tell their readers.
 */
class SC_DLLPUBLIC ListeningPause
{
    ScDocument& mrDoc;
    AutoCalcSwitch maAutoCalc;
    bool mbActive;

    ListeningPause(ListeningPause const&) = delete;
    ListeningPause& operator=(ListeningPause const&) = delete;

public:
    /// @param bPause false makes the guard do nothing (a single change gains nothing from it).
    ListeningPause(ScDocument& rDoc, bool bPause);
    ~ListeningPause();
};

class ExpandRefsSwitch
{
    ScDocument& mrDoc;
    bool mbOldValue;

public:
    ExpandRefsSwitch(ScDocument& rDoc, bool bExpandRefs);
    ~ExpandRefsSwitch();
};

class SC_DLLPUBLIC UndoSwitch
{
    ScDocument& mrDoc;
    bool mbOldValue;

public:
    UndoSwitch(ScDocument& rDoc, bool bUndo);
    ~UndoSwitch();
};

class IdleSwitch
{
    ScDocument& mrDoc;
    bool mbOldValue;

public:
    IdleSwitch(ScDocument& rDoc, bool bEnableIdle);
    ~IdleSwitch();
};

/// Wrapper for ScDocument::DelayFormulaGrouping()
class DelayFormulaGroupingSwitch
{
    ScDocument& mrDoc;
    bool const mbOldValue;

public:
    DelayFormulaGroupingSwitch(ScDocument& rDoc, bool delay);
    ~DelayFormulaGroupingSwitch();
    void reset();
};

/// Wrapper for ScDocument::EnableDelayStartListeningFormulaCells()
class DelayStartListeningFormulaCells
{
    ScColumn& mColumn;
    bool const mbOldValue;

    void ImplDestroy();

public:
    DelayStartListeningFormulaCells(ScColumn& column, bool delay);
    DelayStartListeningFormulaCells(ScColumn& column);
    DelayStartListeningFormulaCells(const DelayStartListeningFormulaCells&) = delete;
    ~DelayStartListeningFormulaCells();
    void set();
};

/// Wrapper for ScDocument::EnableDelayDeletingBroadcasters()
class DelayDeletingBroadcasters
{
    ScDocument& mDoc;
    const bool mOldValue;

public:
    DelayDeletingBroadcasters(ScDocument& doc);
    ~DelayDeletingBroadcasters();
};
}

/* vim:set shiftwidth=4 softtabstop=4 expandtab: */
