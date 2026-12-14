# -*- tab-width: 4; indent-tabs-mode: nil; py-indent-offset: 4 -*-
#
# This file is part of the LibreOffice project.
#
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this
# file, You can obtain one at http://mozilla.org/MPL/2.0/.
#
"""Remove duplicate records on a table of tens of thousands of rows finishes in seconds.

Each row was compared with every unique row before it, and every run of duplicate rows was deleted on its own with
automatic recalculation forced on, so a 5-column table of 24 000 rows that other formulas read froze Calc for hours.
"""
import time

from uitest.framework import UITestCase
from libreoffice.uno.propertyvalue import mkPropertyValues

ROWS = 20000  # data rows, under one header row
COLUMNS = 5
LOOKUPS = 2000  # VLOOKUP formulas on a second sheet that read the table
LIMIT = 30  # seconds; the old code took 44 s here, and hours when nothing was a duplicate on a big sheet
UNDO_LIMIT = 90  # seconds; undoing the 5000 deletions one by one took 140 s, and takes 42 s as one run


def key_of(row):
    """Every 4th row repeats the row above it, so the duplicates are 5000 separate single rows."""
    return row - 1 if row % 4 == 0 and row > 0 else row


def record(key):
    return ("name%d" % key, float(key), key * 1.5, "group%d" % (key % 7), float(key % 3))


class RemoveDuplicatesLarge(UITestCase):

    def run_remove(self, document, include_headers=True):
        start = time.monotonic()
        self.xUITest.executeCommandWithParameters(".uno:HandleDuplicateRecords", mkPropertyValues({
            "Remove": True, "IncludesHeaders": include_headers, "DuplicateRows": True,
            "StartColumn": 0, "StartRow": 0, "EndColumn": COLUMNS - 1, "EndRow": ROWS, "TabNo": 0}))
        document.Sheets.getByIndex(0).getCellByPosition(0, 0).getString()  # waits for the command to finish
        elapsed = time.monotonic() - start
        print("Remove duplicates: %.1f s" % elapsed)
        return elapsed

    def test_large_table_with_lookups(self):
        with self.ui_test.create_doc_in_start_center("calc") as document:
            sheet = document.Sheets.getByIndex(0)
            header = ("Name", "Key", "Value", "Group", "Rest")
            data = (header,) + tuple(record(key_of(row)) for row in range(ROWS))
            sheet.getCellRangeByPosition(0, 0, COLUMNS - 1, ROWS).setDataArray(data)
            document.Sheets.insertNewByName("Lookup", 1)
            lookup = document.Sheets.getByIndex(1)
            formulas = tuple(("name%d" % (i * 7), '=VLOOKUP(A%d;$Sheet1.$A$2:$E$%d;3;0)' % (i + 1, ROWS + 1))
                             for i in range(LOOKUPS))
            lookup.getCellRangeByPosition(0, 0, 1, LOOKUPS - 1).setFormulaArray(formulas)
            # D1 reads a formula, and no reference of the two changes when rows go
            lookup.getCellRangeByPosition(2, 0, 3, 0).setFormulaArray((("=SUM($Sheet1.$B:$B)", "=C1+1"),))
            total_before = sum(float(key_of(row)) for row in range(ROWS))
            self.assertEqual(((total_before, total_before + 1),),
                             lookup.getCellRangeByPosition(2, 0, 3, 0).getDataArray())

            elapsed = self.run_remove(document)

            self.assertLess(elapsed, LIMIT, "Remove duplicates took %.1f s" % elapsed)
            unique = [key for row, key in enumerate(map(key_of, range(ROWS))) if row % 4 != 0 or row == 0]
            expected = (header,) + tuple(record(key) for key in unique)
            self.assertEqual(expected, sheet.getCellRangeByPosition(0, 0, COLUMNS - 1, len(unique)).getDataArray())
            self.assertEqual("", sheet.getCellByPosition(0, len(unique) + 1).getString())
            # The lookups read the shortened table: every key they ask for is still in it.
            for i in (0, 1, 999, LOOKUPS - 1):
                self.assertEqual(i * 7 * 1.5, lookup.getCellByPosition(1, i).getValue())
            total_after = float(sum(unique))
            self.assertEqual(((total_after, total_after + 1),),
                             lookup.getCellRangeByPosition(2, 0, 3, 0).getDataArray())
            # One undo step gives the whole table back, and it does not freeze either.
            start = time.monotonic()
            self.xUITest.executeCommand(".uno:Undo")
            self.assertEqual(data, sheet.getCellRangeByPosition(0, 0, COLUMNS - 1, ROWS).getDataArray())
            elapsed = time.monotonic() - start
            print("Undo remove duplicates: %.1f s" % elapsed)
            self.assertEqual(((total_before, total_before + 1),),
                             lookup.getCellRangeByPosition(2, 0, 3, 0).getDataArray())
            self.assertEqual(7 * 1.5, lookup.getCellByPosition(1, 1).getValue())
            self.assertLess(elapsed, UNDO_LIMIT, "Undoing remove duplicates took %.1f s" % elapsed)
            start = time.monotonic()
            self.xUITest.executeCommand(".uno:Redo")
            self.assertEqual(expected, sheet.getCellRangeByPosition(0, 0, COLUMNS - 1, len(unique)).getDataArray())
            print("Redo remove duplicates: %.1f s" % (time.monotonic() - start))
            self.assertEqual(((total_after, total_after + 1),),
                             lookup.getCellRangeByPosition(2, 0, 3, 0).getDataArray())
            # after it all the formulas still follow their sources
            sheet.getCellByPosition(1, 1).setValue(1000.0)
            self.assertEqual(((total_after + 1000, total_after + 1001),),
                             lookup.getCellRangeByPosition(2, 0, 3, 0).getDataArray())

    def test_duplicate_columns(self):
        """Every 4th column repeats the one before it: five separate columns go, in one undo step."""
        rows, columns = 6, 20
        with self.ui_test.create_doc_in_start_center("calc") as document:
            sheet = document.Sheets.getByIndex(0)
            base = [c - 1 if c % 4 == 3 else c for c in range(columns)]
            data = tuple(tuple(base[c] * 10.0 + r for c in range(columns)) for r in range(rows))
            sheet.getCellRangeByPosition(0, 0, columns - 1, rows - 1).setDataArray(data)
            sheet.getCellRangeByPosition(columns + 1, 0, columns + 1, rows - 1).setFormulaArray(tuple(
                ("=SUM(A%d:T%d)" % (r, r),) for r in range(1, rows + 1)))
            document.Sheets.insertNewByName("Lookup", 1)
            lookup = document.Sheets.getByIndex(1)
            lookup.getCellRangeByPosition(0, 0, 3, 0).setFormulaArray(
                (("=SUM($Sheet1.$A$1:$T$%d)" % rows, "=A1*2", "=SUM($Sheet1.$1:$1)", "=C1+1"),))
            kept = [c for c in range(columns) if c % 4 != 3]
            after = tuple(tuple(row[c] for c in kept) for row in data)

            def check(table):
                last = len(table[0]) - 1
                self.assertEqual(table, sheet.getCellRangeByPosition(0, 0, last, rows - 1).getDataArray())
                total, first_row = sum(map(sum, table)), sum(table[0])
                self.assertEqual(sum(table[rows - 1]), sheet.getCellByPosition(last + 2, rows - 1).getValue())
                self.assertEqual(((total, total * 2, first_row * 2, first_row * 2 + 1),),
                                 lookup.getCellRangeByPosition(0, 0, 3, 0).getDataArray())

            check(data)
            self.xUITest.executeCommandWithParameters(".uno:HandleDuplicateRecords", mkPropertyValues({
                "Remove": True, "IncludesHeaders": False, "DuplicateRows": False,
                "StartColumn": 0, "StartRow": 0, "EndColumn": columns - 1, "EndRow": rows - 1, "TabNo": 0}))
            check(after)
            self.xUITest.executeCommand(".uno:Undo")
            check(data)
            self.xUITest.executeCommand(".uno:Redo")
            check(after)
            sheet.getCellByPosition(0, 0).setValue(1000.0)
            self.assertEqual((sum(map(sum, after)) + 1000) * 2, lookup.getCellByPosition(1, 0).getValue())

    def test_values_equal_across_types_stay_apart(self):
        """A number and the same digits as text are different records; equal numbers and equal texts are one."""
        with self.ui_test.create_doc_in_start_center("calc") as document:
            sheet = document.Sheets.getByIndex(0)
            data = (("1", 1.0), (1.0, 1.0), ("1", 1.0), ("a", 0.0), ("A", 0.0), (-0.0, 0.0), (0.0, 0.0))
            sheet.getCellRangeByPosition(0, 0, 1, len(data) - 1).setDataArray(data)
            self.xUITest.executeCommandWithParameters(".uno:HandleDuplicateRecords", mkPropertyValues({
                "Remove": True, "IncludesHeaders": False, "DuplicateRows": True,
                "StartColumn": 0, "StartRow": 0, "EndColumn": 1, "EndRow": len(data) - 1, "TabNo": 0}))
            expected = (("1", 1.0), (1.0, 1.0), ("a", 0.0), ("A", 0.0), (0.0, 0.0))
            self.assertEqual(expected, sheet.getCellRangeByPosition(0, 0, 1, len(expected) - 1).getDataArray())
            self.assertEqual("", sheet.getCellByPosition(0, len(expected)).getString())

# vim: set shiftwidth=4 softtabstop=4 expandtab:
