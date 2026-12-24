/* -*- Mode: C++; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4; fill-column: 100 -*- */
/*
 * This file is part of the LibreOffice project.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/.
 */

#include "helper/qahelper.hxx"

#include <docoptio.hxx>
#include <document.hxx>
#include <editutil.hxx>
#include <editeng/editobj.hxx>

namespace
{
// Tests of ScQueryIndex, the index of a column that COUNTIF, SUMIF and the *IFS functions use when a
// group of formulas queries one fixed range.
//
// A group of formulas uses the index and a formula alone does not, it reads every cell. So each criterion
// is asked twice, in a group and in formulas with an empty cell between them, and the results have to be
// the same.
class TestQueryIndex : public ScUcalcTestBase
{
protected:
    static constexpr SCROW nData = 200;
    static constexpr SCCOL nCritCol = 3; // D: the criteria
    static constexpr SCCOL nGroupCol = 5; // F and on: the formulas in groups
    static constexpr SCCOL nAloneCol = 20; // U and on: the formulas alone, on every second row

    std::vector<OUString> maCriteria;

    void enter(SCCOL nCol, SCROW nRow, const OUString& rText)
    {
        m_pDoc->SetString(ScAddress(nCol, nRow, 0), rText);
    }

    static std::vector<OUString> formulas(std::u16string_view aCrit)
    {
        OUString c(aCrit);
        return { "=COUNTIF($A$1:$A$200;" + c + ")",
                 "=COUNTIF($A$1:$B$200;" + c + ")",
                 "=COUNTIF($A:$A;" + c + ")",
                 "=SUMIF($A$1:$A$200;" + c + ";$C$1:$C$200)",
                 "=SUMIF($A$1:$A$200;" + c + ")",
                 "=COUNTIFS($A$1:$A$200;" + c + ";$B$1:$B$200;\">3\")",
                 "=SUMIFS($C$1:$C$200;$A$1:$A$200;" + c + ")",
                 "=MAXIFS($C:$C;$A:$A;" + c + ";$B:$B;\"<=7\")",
                 "=AVERAGEIF($A$1:$A$200;" + c + ";$C$1:$C$200)" };
    }

    void setUpData()
    {
        m_pDoc->InsertTab(0, u"Data"_ustr);
        for (SCROW i = 0; i < nData; ++i)
        {
            switch (i % 20)
            {
                case 0: enter(0, i, u"Norte"_ustr); break;
                case 1: enter(0, i, u"NORTE"_ustr); break;
                case 2: enter(0, i, u"norte "_ustr); break;
                case 3: enter(0, i, u"'5"_ustr); break; // number stored as text
                case 4: m_pDoc->SetValue(0, i, 0, 5.0); break;
                case 5: m_pDoc->SetValue(0, i, 0, 0.1 + 0.2); break;
                case 6: m_pDoc->SetValue(0, i, 0, 0.3); break;
                case 7: break; // empty
                case 8: enter(0, i, u"=\"\""_ustr); break;
                case 9: enter(0, i, u"=NA()"_ustr); break;
                case 10: enter(0, i, u"=1/0"_ustr); break;
                case 11: m_pDoc->SetValue(0, i, 0, 0.0); break;
                case 12: m_pDoc->SetValue(0, i, 0, -5.0); break;
                case 13: enter(0, i, "=ROW()*2"); break;
                case 14: enter(0, i, u"=UPPER(\"norte\")"_ustr); break;
                case 15: enter(0, i, u"=TRUE()"_ustr); break;
                case 16: enter(0, i, u"2026-12-24"_ustr); break;
                case 17: m_pDoc->SetValue(0, i, 0, 1e15 + 0.5 * (i / 20)); break;
                case 18: enter(0, i, u"\u00d1and\u00fa"_ustr); break;
                case 19: enter(0, i, u"\u00f1AND\u00da"_ustr); break;
            }
            m_pDoc->SetValue(1, i, 0, i % 11);
            if (i % 13 == 0)
                enter(2, i, u"text"_ustr);
            else
                m_pDoc->SetValue(2, i, 0, i * 0.1);
        }
        ScFieldEditEngine& rEE = m_pDoc->GetEditEngine();
        rEE.SetTextCurrentDefaults(u"Norte"_ustr);
        m_pDoc->SetEditText(ScAddress(0, 7, 0), rEE.CreateTextObject());

        maCriteria = { u"Norte"_ustr, u"norte "_ustr, u"=norte"_ustr,  u"nor"_ustr,
                       u"nor*"_ustr,  u"n?rte"_ustr,  u"<>norte"_ustr, u">m"_ustr,
                       u"5"_ustr,     u"=5"_ustr,     u">5"_ustr,      u">=5"_ustr,
                       u"<5"_ustr,    u"<=5"_ustr,    u"<>5"_ustr,     u"0"_ustr,
                       u"=0"_ustr,    u">0"_ustr,     u"<0"_ustr,      u"0.3"_ustr,
                       u"<0.3"_ustr,  u"<=0.3"_ustr,  u">0.3"_ustr,    u">=0.3"_ustr,
                       u"="_ustr,     u"<>"_ustr,     u"#N/A"_ustr,    u"#DIV/0!"_ustr,
                       u"TRUE"_ustr,  u"2026-12-24"_ustr, u">2026-12-23"_ustr, u"-5"_ustr,
                       u"\u00f1and\u00fa"_ustr, u"nobody"_ustr, u"1000000000000000"_ustr,
                       u"<=1000000000000001"_ustr, u"1000000000000001"_ustr, u">1000000000000001"_ustr,
                       u"text"_ustr,  u"1E+300"_ustr };
        // The criteria as text, as a number, and an empty cell at the end.
        size_t n = maCriteria.size();
        for (size_t i = 0; i < n; ++i)
            m_pDoc->SetTextCell(ScAddress(nCritCol, i, 0), maCriteria[i]);
        for (double f : { 5.0, 0.0, 0.3, 0.1 + 0.2, -5.0, 1e15, 1e15 + 1, 12345.0 })
        {
            maCriteria.push_back("number " + OUString::number(f));
            m_pDoc->SetValue(nCritCol, n++, 0, f);
        }
        maCriteria.push_back(u"empty cell"_ustr);

        for (size_t i = 0; i < maCriteria.size(); ++i)
        {
            std::vector<OUString> aFormulas = formulas(Concat2View("$D" + OUString::number(i + 1)));
            for (size_t j = 0; j < aFormulas.size(); ++j)
            {
                enter(nGroupCol + j, i, aFormulas[j]);
                enter(nAloneCol + j, i * 2, aFormulas[j]);
            }
        }
    }

    void compare(const OUString& rWhen)
    {
        size_t nFormulas = formulas(u"").size();
        for (size_t i = 0; i < maCriteria.size(); ++i)
            for (size_t j = 0; j < nFormulas; ++j)
            {
                OUString aGroup = m_pDoc->GetString(nGroupCol + j, i, 0);
                OUString aAlone = m_pDoc->GetString(nAloneCol + j, i * 2, 0);
                OString aMsg = OUString(rWhen + ", criterion \"" + maCriteria[i] + "\": "
                                        + m_pDoc->GetFormula(nGroupCol + j, i, 0))
                                   .toUtf8();
                CPPUNIT_ASSERT_EQUAL_MESSAGE(aMsg.getStr(), aAlone, aGroup);
                CPPUNIT_ASSERT_EQUAL_MESSAGE(aMsg.getStr(),
                                             m_pDoc->GetValue(nAloneCol + j, i * 2, 0),
                                             m_pDoc->GetValue(nGroupCol + j, i, 0));
            }
    }

    double group(size_t nFormula, std::u16string_view aCriterion)
    {
        auto it = std::find(maCriteria.begin(), maCriteria.end(), aCriterion);
        CPPUNIT_ASSERT(it != maCriteria.end());
        return m_pDoc->GetValue(nGroupCol + nFormula, it - maCriteria.begin(), 0);
    }
};

CPPUNIT_TEST_FIXTURE(TestQueryIndex, testSameResults)
{
    sc::AutoCalcSwitch aAutoCalc(*m_pDoc, true);
    setUpData();
    compare(u"first calculation"_ustr);
    // Not only equal but right: 10 rows each of "Norte", "NORTE" and =UPPER("norte"), and one edit cell.
    CPPUNIT_ASSERT_EQUAL(31.0, group(0, u"Norte"));
    // 10 numbers and 10 texts "5".
    CPPUNIT_ASSERT_EQUAL(20.0, group(0, u"5"));
    CPPUNIT_ASSERT_EQUAL(20.0, group(0, u"0.3"));
    CPPUNIT_ASSERT_EQUAL(20.0, group(0, u"\u00f1and\u00fa"));
    CPPUNIT_ASSERT_EQUAL(0.0, group(0, u"nobody"));

    m_pDoc->CalcAll();
    compare(u"hard recalculation"_ustr);
}

CPPUNIT_TEST_FIXTURE(TestQueryIndex, testDocumentOptions)
{
    sc::AutoCalcSwitch aAutoCalc(*m_pDoc, true);
    setUpData();
    ScDocOptions aOld = m_pDoc->GetDocOptions();
    for (bool bWholeCell : { true, false })
        for (auto eType : { utl::SearchParam::SearchType::Normal, utl::SearchParam::SearchType::Wildcard,
                            utl::SearchParam::SearchType::Regexp })
        {
            ScDocOptions aOptions = aOld;
            aOptions.SetMatchWholeCell(bWholeCell);
            aOptions.SetFormulaWildcardsEnabled(eType == utl::SearchParam::SearchType::Wildcard);
            aOptions.SetFormulaRegexEnabled(eType == utl::SearchParam::SearchType::Regexp);
            m_pDoc->SetDocOptions(aOptions);
            m_pDoc->CalcAll();
            compare("options " + OUString::boolean(bWholeCell) + "/"
                    + OUString::number(static_cast<int>(eType)));
        }
    m_pDoc->SetDocOptions(aOld);
}

CPPUNIT_TEST_FIXTURE(TestQueryIndex, testChanges)
{
    sc::AutoCalcSwitch aAutoCalc(*m_pDoc, true);
    setUpData();
    compare(u"first calculation"_ustr);
    double fBefore = group(0, u"Norte");

    enter(0, 4, u"norte"_ustr);
    compare(u"a number overwritten with text"_ustr);
    CPPUNIT_ASSERT_EQUAL(fBefore + 1, group(0, u"Norte"));

    m_pDoc->SetValue(0, 0, 0, 5.0);
    compare(u"a text overwritten with a number"_ustr);
    CPPUNIT_ASSERT_EQUAL(fBefore, group(0, u"Norte"));

    // Below the data, only the whole column ranges see it.
    double fColumn = group(2, u"Norte");
    enter(0, 500, u"norte"_ustr);
    compare(u"a value below the data"_ustr);
    CPPUNIT_ASSERT_EQUAL(fColumn + 1, group(2, u"Norte"));

    // A formula in the queried range changes its result because its own precedent changed.
    enter(0, 5, u"=E1"_ustr);
    enter(4, 0, u"norte"_ustr);
    compare(u"a formula of the range recalculated"_ustr);
    CPPUNIT_ASSERT_EQUAL(fBefore + 1, group(0, u"Norte"));
    m_pDoc->SetValue(4, 0, 0, 5.0);
    compare(u"a formula of the range recalculated to a number"_ustr);
    CPPUNIT_ASSERT_EQUAL(fBefore, group(0, u"Norte"));

    // The calculation comes later than the change.
    m_pDoc->SetAutoCalc(false);
    enter(0, 6, u"norte"_ustr);
    m_pDoc->SetAutoCalc(true);
    compare(u"changed with automatic calculation off"_ustr);
    CPPUNIT_ASSERT_EQUAL(fBefore + 1, group(0, u"Norte"));

    ScMarkData aMark(m_pDoc->GetSheetLimits());
    aMark.SelectOneTable(0);
    m_pDoc->DeleteArea(0, 1, 0, 1, aMark, InsertDeleteFlags::CONTENTS);
    compare(u"a cell cleared"_ustr);
    CPPUNIT_ASSERT_EQUAL(fBefore, group(0, u"Norte"));
}

CPPUNIT_TEST_FIXTURE(TestQueryIndex, testStructureChanges)
{
    sc::AutoCalcSwitch aAutoCalc(*m_pDoc, true);
    setUpData();
    // The formulas move to another sheet's data when sheets are inserted, moved or deleted, and the ranges
    // move or shrink with rows and columns. Every step has a value written after it, to see that what
    // moved is still told of changes.
    m_pDoc->InsertTab(1, u"Results"_ustr);
    for (size_t i = 0; i < 20; ++i)
    {
        m_pDoc->SetString(ScAddress(0, i, 1), "=COUNTIF($Data.$A$1:$A$200;\"norte\")+0*ROW()");
        m_pDoc->SetString(ScAddress(1, i, 1), "=SUMIFS($Data.$C$1:$C$200;$Data.$A$1:$A$200;\">=5\")+0*ROW()");
    }
    m_pDoc->SetString(ScAddress(2, 0, 1), u"=COUNTIF($Data.$A$1:$A$200;\"norte\")"_ustr);
    m_pDoc->SetString(ScAddress(3, 0, 1), u"=SUMIFS($Data.$C$1:$C$200;$Data.$A$1:$A$200;\">=5\")"_ustr);

    auto check = [this](const char* pWhen, double fNorte) {
        SCTAB nRes = 0;
        SCTAB nDataTab = 0;
        CPPUNIT_ASSERT(m_pDoc->GetTable(u"Results"_ustr, nRes));
        CPPUNIT_ASSERT(m_pDoc->GetTable(u"Data"_ustr, nDataTab));
        for (SCROW i = 0; i < 20; ++i)
        {
            CPPUNIT_ASSERT_EQUAL_MESSAGE(pWhen, fNorte, m_pDoc->GetValue(0, i, nRes));
            CPPUNIT_ASSERT_EQUAL_MESSAGE(pWhen, m_pDoc->GetValue(3, 0, nRes),
                                         m_pDoc->GetValue(1, i, nRes));
        }
        CPPUNIT_ASSERT_EQUAL_MESSAGE(pWhen, fNorte, m_pDoc->GetValue(2, 0, nRes));

        // Ask again for the same addresses, where other cells may be now: new formulas, in a group and alone.
        for (SCTAB nTab = 0; nTab < m_pDoc->GetTableCount(); ++nTab)
        {
            OUString aName;
            m_pDoc->GetName(nTab, aName);
            if (nTab == nRes)
                continue;
            for (const char* pCol : { "A", "B" })
            {
                const OUString aCol = OUString::createFromAscii(pCol);
                const OUString aFormula = "=COUNTIF($" + aName + ".$" + aCol + "$1:$" + aCol
                                          + "$200;\"norte\")";
                for (SCROW i = 0; i < 12; ++i)
                    m_pDoc->SetString(ScAddress(5, i, nRes), aFormula);
                m_pDoc->SetString(ScAddress(7, 0, nRes), aFormula);
                const OString aMsg = OString::Concat(pWhen) + ": " + aFormula.toUtf8();
                for (SCROW i = 0; i < 12; ++i)
                    CPPUNIT_ASSERT_EQUAL_MESSAGE(aMsg.getStr(), m_pDoc->GetValue(7, 0, nRes),
                                                 m_pDoc->GetValue(5, i, nRes));
            }
        }
        return nDataTab;
    };
    check("start", 31);

    m_pDoc->InsertTab(0, u"First"_ustr);
    SCTAB nTab = check("sheet inserted before", 31);
    m_pDoc->SetValue(0, 0, nTab, 5.0);
    check("changed after inserting a sheet", 30);

    m_pDoc->MoveTab(nTab, 0);
    nTab = check("sheet moved", 30);
    m_pDoc->SetString(ScAddress(0, 0, nTab), u"norte"_ustr);
    check("changed after moving a sheet", 31);

    SCTAB nFirst = 0;
    CPPUNIT_ASSERT(m_pDoc->GetTable(u"First"_ustr, nFirst));
    m_pDoc->DeleteTab(nFirst);
    nTab = check("sheet deleted", 31);

    m_pDoc->InsertRow(ScRange(0, 10, nTab, m_pDoc->MaxCol(), 12, nTab));
    check("rows inserted", 31);
    m_pDoc->SetString(ScAddress(0, 11, nTab), u"norte"_ustr);
    check("changed in the inserted rows", 32);

    m_pDoc->DeleteRow(ScRange(0, 10, nTab, m_pDoc->MaxCol(), 12, nTab));
    check("rows deleted", 31);
    m_pDoc->SetValue(0, 0, nTab, 7.0);
    check("changed after deleting rows", 30);

    m_pDoc->InsertCol(ScRange(0, 0, nTab, 0, m_pDoc->MaxRow(), nTab));
    check("column inserted", 30);
    m_pDoc->SetString(ScAddress(1, 0, nTab), u"norte"_ustr);
    check("changed after inserting a column", 31);

    m_pDoc->DeleteCol(ScRange(0, 0, nTab, 0, m_pDoc->MaxRow(), nTab));
    check("column deleted", 31);
    m_pDoc->SetValue(0, 0, nTab, 7.0);
    check("changed after deleting a column", 30);
}
}

CPPUNIT_PLUGIN_IMPLEMENT();

/* vim:set shiftwidth=4 softtabstop=4 expandtab: */
