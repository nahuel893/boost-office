/* -*- Mode: C++; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4 -*- */
/*
 * This file is part of the LibreOffice project.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/.
 */

#include <o3tl/deleter.hxx>
#include <scopetools.hxx>
#include <document.hxx>
#include <column.hxx>
#include <refupdatecontext.hxx>

namespace sc {

AutoCalcSwitch::AutoCalcSwitch(ScDocument& rDoc, bool bAutoCalc) :
    mrDoc(rDoc), mbOldValue(rDoc.GetAutoCalc())
{
    mrDoc.SetAutoCalc(bAutoCalc);
}

AutoCalcSwitch::~AutoCalcSwitch()
{
    mrDoc.SetAutoCalc(mbOldValue);
}

ListeningPause::ListeningPause(ScDocument& rDoc, bool bPause) :
    mrDoc(rDoc), maAutoCalc(rDoc, bPause ? false : rDoc.GetAutoCalc()),
    mbActive(bPause && !rDoc.GetNoListening())
{
    if (!mbActive)
        return;

    mrDoc.EndAllListeners();
    mrDoc.SetNoListening(true);
}

ListeningPause::~ListeningPause()
{
    if (!mbActive)
        return;

    mrDoc.SetNoListening(false);
    mrDoc.StartAllListeners();

    // A formula made dirty during the pause told nobody, as nothing listened: the formulas reading it would
    // keep their old results. Which ones those are is not known anymore, so all are calculated again.
    sc::SetFormulaDirtyContext aCxt;
    mrDoc.SetAllFormulasDirty(aCxt);

    // Dirty set this way does not mark the sheets as changed, and an unchanged sheet is saved to .ods by copying
    // its stored XML, old results included.
    mrDoc.InvalidateStreamOnSave();
}

ExpandRefsSwitch::ExpandRefsSwitch(ScDocument& rDoc, bool bExpandRefs) :
    mrDoc(rDoc), mbOldValue(rDoc.IsExpandRefs())
{
    mrDoc.SetExpandRefs(bExpandRefs);
}

ExpandRefsSwitch::~ExpandRefsSwitch()
{
    mrDoc.SetExpandRefs(mbOldValue);
}

UndoSwitch::UndoSwitch(ScDocument& rDoc, bool bUndo) :
    mrDoc(rDoc), mbOldValue(rDoc.IsUndoEnabled())
{
    mrDoc.EnableUndo(bUndo);
}

UndoSwitch::~UndoSwitch()
{
    mrDoc.EnableUndo(mbOldValue);
}

IdleSwitch::IdleSwitch(ScDocument& rDoc, bool bEnableIdle) :
    mrDoc(rDoc), mbOldValue(rDoc.IsIdleEnabled())
{
    mrDoc.EnableIdle(bEnableIdle);
}

IdleSwitch::~IdleSwitch()
{
    mrDoc.EnableIdle(mbOldValue);
}

DelayFormulaGroupingSwitch::DelayFormulaGroupingSwitch(ScDocument& rDoc, bool delay) :
    mrDoc(rDoc), mbOldValue(rDoc.IsDelayedFormulaGrouping())
{
    mrDoc.DelayFormulaGrouping(delay);
}

DelayFormulaGroupingSwitch::~DelayFormulaGroupingSwitch()
{
    suppress_fun_call_w_exception(mrDoc.DelayFormulaGrouping(mbOldValue));
}

void DelayFormulaGroupingSwitch::reset()
{
    mrDoc.DelayFormulaGrouping(mbOldValue);
}

DelayStartListeningFormulaCells::DelayStartListeningFormulaCells(ScColumn& column, bool delay)
    : mColumn(column), mbOldValue(column.GetDoc().IsEnabledDelayStartListeningFormulaCells(&column))
{
    column.GetDoc().EnableDelayStartListeningFormulaCells(&column, delay);
}

DelayStartListeningFormulaCells::DelayStartListeningFormulaCells(ScColumn& column)
    : mColumn(column), mbOldValue(column.GetDoc().IsEnabledDelayStartListeningFormulaCells(&column))
{
}

void DelayStartListeningFormulaCells::ImplDestroy()
{
    mColumn.GetDoc().EnableDelayStartListeningFormulaCells(&mColumn, mbOldValue);
}

DelayStartListeningFormulaCells::~DelayStartListeningFormulaCells()
{
    suppress_fun_call_w_exception(ImplDestroy());
}

void DelayStartListeningFormulaCells::set()
{
    mColumn.GetDoc().EnableDelayStartListeningFormulaCells(&mColumn, true);
}

DelayDeletingBroadcasters::DelayDeletingBroadcasters(ScDocument& doc)
    : mDoc( doc )
    , mOldValue( mDoc.IsDelayedDeletingBroadcasters())
{
    mDoc.EnableDelayDeletingBroadcasters( true );
}

DelayDeletingBroadcasters::~DelayDeletingBroadcasters()
{
    suppress_fun_call_w_exception(mDoc.EnableDelayDeletingBroadcasters(mOldValue));
}

}

/* vim:set shiftwidth=4 softtabstop=4 expandtab: */
