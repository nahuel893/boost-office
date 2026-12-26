/* -*- Mode: C++; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4; fill-column: 100 -*- */
/*
 * This file is part of the LibreOffice project.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/.
 */

#pragma once

#include "address.hxx"
#include "queryentry.hxx"

#include <rtl/math.hxx>
#include <svl/listener.hxx>
#include <svl/sharedstring.hxx>

#include <memory>
#include <unordered_map>
#include <vector>

class ScDocument;
class ScFormulaCell;
struct ScComplexRefData;
struct ScInterpreterContext;
struct ScQueryParam;

namespace sc
{
enum class QueryIndexKind
{
    ByValue,
    ByString
};

struct QueryIndexKey
{
    ScRange maRange; ///< one column
    QueryIndexKind meKind;
    bool operator==(const QueryIndexKey& r) const
    {
        return maRange == r.maRange && meKind == r.meKind;
    }
};

struct QueryIndexKeyHash
{
    size_t operator()(const QueryIndexKey& r) const
    {
        return r.maRange.hashStartColumn() * 2 + (r.meKind == QueryIndexKind::ByString ? 1 : 0);
    }
};
}

/** Index of the cells of one column range, to find those that match a criterion of COUNTIF, SUMIF or the
    *IFS functions without reading all of them.

    It finds exactly the cells that ScQueryEvaluator accepts:
    - Numbers are kept sorted. The ones around the queried number are compared one by one, with the same
      approximate comparison.
    - Texts are kept in a hash map by the identity of their case insensitive shared string, which is what
      ScQueryEvaluator compares for "equal". No collator is involved, so the order of the texts does not
      matter (the problem that keeps ScSortedRangeCache disabled, tdf#151958).

    Criteria it cannot answer (wildcards, regular expressions, parts of cells, "<>", empty cells, text
    ranges) are left to the iterators.
 */
class ScQueryIndex final : public SvtListener
{
public:
    /** What the index was made for. A text criterion is compared with the text of all cells, also of the
        numeric ones, which is slow to get, so it is only done when there is such a criterion. */
    using Kind = sc::QueryIndexKind;
    using Key = sc::QueryIndexKey;

    ScQueryIndex(ScDocument& rDoc, const Key& rKey, const ScQueryParam& rParam,
                 ScInterpreterContext& rContext);

    /** The indexes of all the columns of the query, in order.

        @return false if the query has to read the cells: the index does not know the criterion, or would
                not be used often enough to be worth it. */
    static bool getIndexes(std::vector<std::shared_ptr<const ScQueryIndex>>& rIndexes,
                           ScDocument& rDoc, const ScQueryParam& rParam, SCTAB nTab,
                           const ScFormulaCell* pCell, const ScComplexRefData* pRefData,
                           ScInterpreterContext& rContext);

    /// Forget the index when a cell of the range changes.
    virtual void Notify(const SfxHint& rHint) override;

    const Key& getKey() const { return maKey; }
    SCCOL getCol() const { return maKey.maRange.aStart.Col(); }

    size_t count(const ScQueryEntry& rEntry) const
    {
        size_t nCount = 0;
        visit(
            rEntry, [&nCount](size_t nFirst, size_t nLast) { nCount += nLast - nFirst; },
            [&nCount](const std::vector<SCROW>& rRows) { nCount += rRows.size(); });
        return nCount;
    }

    /// Calls rFunc(row) once for each matching cell, in no particular order.
    template <typename Func> void forEachRow(const ScQueryEntry& rEntry, const Func& rFunc) const
    {
        visit(
            rEntry,
            [this, &rFunc](size_t nFirst, size_t nLast) {
                for (size_t i = nFirst; i < nLast; ++i)
                    rFunc(maNumbers[i].mnRow);
            },
            [&rFunc](const std::vector<SCROW>& rRows) {
                for (SCROW nRow : rRows)
                    rFunc(nRow);
            });
    }

private:
    struct Number
    {
        double mfValue;
        SCROW mnRow;
    };

    struct Text
    {
        svl::SharedString maString; ///< keeps the string, whose address is the key, in the pool
        std::vector<SCROW> maRows;
    };

    /** Finds the numbers near enough to fValue to be possibly equal to it, as a range of maNumbers. */
    std::pair<size_t, size_t> getNeighbours(double fValue) const;

    /// Calls rNumbers(first, last) for ranges of maNumbers, and rRows(rows) for texts.
    template <typename Numbers, typename Rows>
    void visit(const ScQueryEntry& rEntry, const Numbers& rNumbers, const Rows& rRows) const
    {
        const ScQueryEntry::Item& rItem = rEntry.GetQueryItem();
        if (rItem.meType == ScQueryEntry::ByValue)
        {
            const double fQuery = rItem.mfVal;
            const auto [nNear, nNearEnd] = getNeighbours(fQuery);
            if (rEntry.eOp == SC_LESS || rEntry.eOp == SC_LESS_EQUAL)
                rNumbers(0, nNear);
            // The comparisons of ScQueryEvaluator::compareByValue().
            for (size_t i = nNear; i < nNearEnd; ++i)
            {
                const double fValue = maNumbers[i].mfValue;
                const bool bEqual = rtl::math::approxEqual(fValue, fQuery);
                bool bMatch = false;
                switch (rEntry.eOp)
                {
                    case SC_EQUAL:
                        bMatch = bEqual;
                        break;
                    case SC_LESS:
                        bMatch = fValue < fQuery && !bEqual;
                        break;
                    case SC_LESS_EQUAL:
                        bMatch = fValue < fQuery || bEqual;
                        break;
                    case SC_GREATER:
                        bMatch = fValue > fQuery && !bEqual;
                        break;
                    case SC_GREATER_EQUAL:
                        bMatch = fValue > fQuery || bEqual;
                        break;
                    default:
                        break;
                }
                if (bMatch)
                    rNumbers(i, i + 1);
            }
            if (rEntry.eOp == SC_GREATER || rEntry.eOp == SC_GREATER_EQUAL)
                rNumbers(nNearEnd, maNumbers.size());
        }

        // A number written as a text criterion, "5" or "=5", also matches cells with the text "5". A
        // number given as a number has no string and matches no text.
        if (rEntry.eOp == SC_EQUAL && !rItem.maString.isEmpty())
        {
            auto it = maTexts.find(rItem.maString.getDataIgnoreCase());
            if (it != maTexts.end())
                rRows(it->second.maRows);
        }
    }

    ScDocument& mrDoc;
    const Key maKey;
    std::vector<Number> maNumbers; ///< sorted by value, only for Kind::ByValue
    std::unordered_map<const rtl_uString*, Text> maTexts;
};

/// The indexes of a document. Struct because document.hxx should not include this.
struct ScQueryIndexMap
{
    /// Without an index the range was asked for once, and gets one if it is asked for again.
    std::unordered_map<sc::QueryIndexKey, std::shared_ptr<ScQueryIndex>, sc::QueryIndexKeyHash> maMap;
};

/* vim:set shiftwidth=4 softtabstop=4 expandtab: */
