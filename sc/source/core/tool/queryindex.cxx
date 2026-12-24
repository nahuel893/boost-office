/* -*- Mode: C++; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4; fill-column: 100 -*- */
/*
 * This file is part of the LibreOffice project.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/.
 */

#include <queryindex.hxx>

#include <cellvalue.hxx>
#include <docoptio.hxx>
#include <document.hxx>
#include <formulacell.hxx>
#include <mtvelements.hxx>
#include <queryevaluator.hxx>
#include <queryparam.hxx>
#include <refdata.hxx>
#include <table.hxx>

#include <svl/hint.hxx>

#include <algorithm>
#include <cmath>

namespace
{
/// Below these the index costs more than it saves.
constexpr SCROW nMinRows = 10;
constexpr SCROW nMinGroupLength = 10;
}

ScQueryIndex::ScQueryIndex(ScDocument& rDoc, const Key& rKey, const ScQueryParam& rParam,
                           ScInterpreterContext& rContext)
    : mrDoc(rDoc)
    , maKey(rKey)
{
    ScRange aData = maKey.maRange;
    if (!mrDoc.GetDataAreaSubrange(aData))
        return; // no data

    const SCCOL nCol = aData.aStart.Col();
    const SCTAB nTab = aData.aStart.Tab();
    ScQueryEvaluator aEvaluator(mrDoc, *mrDoc.FetchTable(nTab), rParam, &rContext);
    sc::ColumnBlockPosition aBlockPos;
    if (!mrDoc.InitColumnBlockPosition(aBlockPos, nTab, nCol))
        return;

    for (SCROW nRow = aData.aStart.Row(); nRow <= aData.aEnd.Row(); ++nRow)
    {
        ScRefCellValue aCell(mrDoc, ScAddress(nCol, nRow, nTab), aBlockPos);
        if (aCell.isEmpty())
            continue;

        if (maKey.meKind == Kind::ByValue
            && ScQueryEvaluator::isQueryByValue(SC_EQUAL, ScQueryEntry::ByValue, aCell))
        {
            const double fValue = aCell.getValue();
            if (!std::isnan(fValue)) // NaN matches nothing, and cannot be sorted
                maNumbers.push_back({ fValue, nRow });
            continue;
        }

        svl::SharedString aString = aEvaluator.getCellSharedString(aCell, nRow, nCol);
        if (aString.isEmpty())
            continue; // only criteria that match empty cells find it
        Text& rText = maTexts[aString.getDataIgnoreCase()];
        if (rText.maRows.empty())
            rText.maString = std::move(aString);
        rText.maRows.push_back(nRow);
    }

    std::sort(maNumbers.begin(), maNumbers.end(),
              [](const Number& a, const Number& b) { return a.mfValue < b.mfValue; });
}

std::pair<size_t, size_t> ScQueryIndex::getNeighbours(double fValue) const
{
    // Much wider than what rtl::math::approxEqual() accepts (a difference of 2^-48 or so of the value):
    // each number in it gets compared, so it only has to be wide enough.
    const double fDistance = std::abs(fValue) * 0x1p-40;
    auto itFirst = std::lower_bound(maNumbers.begin(), maNumbers.end(), fValue - fDistance,
                                    [](const Number& r, double f) { return r.mfValue < f; });
    auto itLast = std::upper_bound(itFirst, maNumbers.end(), fValue + fDistance,
                                   [](double f, const Number& r) { return f < r.mfValue; });
    return { itFirst - maNumbers.begin(), itLast - maNumbers.begin() };
}

bool ScQueryIndex::getIndexes(std::vector<std::shared_ptr<const ScQueryIndex>>& rIndexes,
                              ScDocument& rDoc, const ScQueryParam& rParam, SCTAB nTab,
                              const ScFormulaCell* pCell, const ScComplexRefData* pRefData,
                              ScInterpreterContext& rContext)
{
    // Only a group of formulas that all query the same rows asks often enough.
    if (!pCell || !pCell->GetCellGroup() || pCell->GetCellGroup()->mnLength < nMinGroupLength)
        return false;
    if (!pRefData || pRefData->Ref1.IsRowRel() || pRefData->Ref2.IsRowRel())
        return false;
    if (rParam.nRow2 - rParam.nRow1 < nMinRows)
        return false;

    const ScQueryEntry& rEntry = rParam.GetEntry(0);
    if (!rEntry.bDoQuery || rParam.GetEntry(1).bDoQuery || rEntry.GetQueryItems().size() != 1)
        return false;
    if (!rParam.bByRow || rParam.bHasHeader || rParam.mbRangeLookup || rParam.bCaseSens
        || rParam.eSearchType != utl::SearchParam::SearchType::Normal)
        return false;

    const ScQueryEntry::Item& rItem = rEntry.GetQueryItem();
    if (rItem.mbMatchEmpty || rItem.mbRoundForFilter)
        return false;
    Kind eKind;
    switch (rItem.meType)
    {
        case ScQueryEntry::ByValue:
            if (!std::isfinite(rItem.mfVal))
                return false;
            if (rEntry.eOp != SC_EQUAL && rEntry.eOp != SC_LESS && rEntry.eOp != SC_LESS_EQUAL
                && rEntry.eOp != SC_GREATER && rEntry.eOp != SC_GREATER_EQUAL)
                return false;
            eKind = Kind::ByValue;
            break;
        case ScQueryEntry::ByString:
            if (rEntry.eOp != SC_EQUAL || rItem.maString.isEmpty())
                return false;
            eKind = Kind::ByString;
            break;
        default:
            return false;
    }
    // Otherwise a text criterion looks for a part of the cell.
    if (rEntry.eOp == SC_EQUAL && !rItem.maString.isEmpty()
        && !ScQueryEvaluator::isMatchWholeCell(rDoc, rEntry.eOp))
        return false;

    // Cells whose value depends on who asks (MULTIPLE.OPERATIONS) or on when (iterated references), or
    // whose changes would not be noticed.
    if (rDoc.IsInInterpreterTableOp() || rDoc.GetDocOptions().IsIter() || rDoc.GetNoListening())
        return false;

    for (SCCOL nCol : rDoc.GetAllocatedColumnsRange(nTab, rParam.nCol1, rParam.nCol2))
    {
        const ScRange aRange(nCol, rParam.nRow1, nTab, nCol, rParam.nRow2, nTab);
        if (aRange.Contains(pCell->aPos))
            return false;
        std::shared_ptr<const ScQueryIndex> pIndex
            = rDoc.GetQueryIndex({ aRange, eKind }, rParam, rContext);
        if (!pIndex)
            return false;
        rIndexes.push_back(std::move(pIndex));
    }
    return true;
}

void ScQueryIndex::Notify(const SfxHint& rHint)
{
    if (mrDoc.IsInDtorClear())
        return;
    if (rHint.GetId() == SfxHintId::ScDataChanged || rHint.GetId() == SfxHintId::ScAreaChanged)
        mrDoc.RemoveQueryIndex(Key(maKey)); // a copy, as this is deleted
}

/* vim:set shiftwidth=4 softtabstop=4 expandtab: */
