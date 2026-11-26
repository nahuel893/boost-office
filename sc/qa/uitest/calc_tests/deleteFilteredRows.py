# -*- tab-width: 4; indent-tabs-mode: nil; py-indent-offset: 4 -*-
#
# This file is part of the LibreOffice project.
#
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this
# file, You can obtain one at http://mozilla.org/MPL/2.0/.
#
"""Deleting the rows a filter shows finishes in seconds on a sheet full of formulas.

Filtered rows are separate spans. Each span was deleted on its own, and every deletion ended and restarted the
listening of all the formulas below it, so deleting some 300 filtered rows froze Calc for minutes.
"""
import tempfile
import time
from pathlib import Path

from uitest.framework import UITestCase
from libreoffice.uno.propertyvalue import mkPropertyValues
from com.sun.star.sheet import TableFilterField
from com.sun.star.sheet.FilterOperator import EQUAL

ROWS = 20000  # data rows, under one header row
LOOKUPS = 2000  # VLOOKUP formulas on a second sheet that read the table
LIMIT = 15  # seconds; the old code took 35 s here and a quarter of an hour on a big workbook


def rejected(i):
    return i % 60 == 10


class DeleteFilteredRows(UITestCase):

    def check_second_level(self, lookup, total, key10_found):
        """Formulas that read other formulas, or a whole column, hold the values of the current data.

        Their own references do not change when rows go, so only a notification from what they read reaches them.
        """
        self.assertEqual(total * 2, lookup.getCellByPosition(3, 0).getValue())  # reads the SUM cell
        self.assertEqual(total, lookup.getCellByPosition(4, 0).getValue())  # sums the whole column
        self.assertEqual(total + 1, lookup.getCellByPosition(5, 0).getValue())  # reads the whole-column sum
        self.assertEqual(0.0 if key10_found else 1.0, lookup.getCellByPosition(6, 0).getValue())  # reads a lookup

    def check_dependents_follow(self, document, row, key):
        """Editing a value reaches the formulas that read it: on its row, through a range, and on the other sheet.

        The edit is undone, so the deletion is again the last step of the undo stack.
        """
        sheet, lookup = document.Sheets.getByIndex(0), document.Sheets.getByIndex(1)
        total = lookup.getCellByPosition(2, 0).getValue()
        old = sheet.getCellByPosition(1, row).getValue()
        sheet.getCellByPosition(1, row).setValue(old + 1000)
        self.assertEqual((old + 1000) * 2, sheet.getCellByPosition(2, row).getValue())
        self.assertEqual(old + 1000, sheet.getCellByPosition(3, row).getValue())
        self.assertEqual(old + 1000, lookup.getCellByPosition(1, key // 10).getValue())
        self.assertEqual(total + 1000, lookup.getCellByPosition(2, 0).getValue())
        document.UndoManager.undo()
        self.assertEqual(old, sheet.getCellByPosition(1, row).getValue())
        self.assertEqual(total, lookup.getCellByPosition(2, 0).getValue())

    def test_delete_filtered_rows(self):
        with self.ui_test.create_doc_in_start_center("calc") as document:
            sheet = document.Sheets.getByIndex(0)
            header = ("Key", "Value", "Double", "Found", "Reason")
            values = tuple((float(i), i * 3.0) for i in range(ROWS))
            sheet.getCellRangeByPosition(0, 0, 4, 0).setDataArray((header,))
            sheet.getCellRangeByPosition(0, 1, 1, ROWS).setDataArray(values)
            sheet.getCellRangeByPosition(2, 1, 3, ROWS).setFormulaArray(tuple(
                ("=B%d*2" % r, "=VLOOKUP(A%d;$A$2:$B$%d;2;0)" % (r, ROWS + 1)) for r in range(2, ROWS + 2)))
            sheet.getCellRangeByPosition(4, 1, 4, ROWS).setDataArray(tuple(
                ("nostock" if rejected(i) else "ok",) for i in range(ROWS)))
            document.Sheets.insertNewByName("Lookup", 1)
            lookup = document.Sheets.getByIndex(1)
            lookup.getCellRangeByPosition(0, 0, 1, LOOKUPS - 1).setFormulaArray(tuple(
                (str(i * 10), "=VLOOKUP(A%d;$Sheet1.$A$2:$B$%d;2;0)" % (i + 1, ROWS + 1)) for i in range(LOOKUPS)))
            lookup.getCellByPosition(2, 0).setFormula("=SUM($Sheet1.$B$2:$B$%d)" % (ROWS + 1))
            lookup.getCellRangeByPosition(3, 0, 6, 0).setFormulaArray(
                (("=C1*2", "=SUM($Sheet1.$B:$B)", "=E1+1", "=IF(ISERROR(B2);1;0)"),))
            before = sheet.getCellRangeByPosition(0, 0, 4, ROWS).getDataArray()
            total_before = sum(i * 3.0 for i in range(ROWS))
            self.check_second_level(lookup, total_before, True)

            table = sheet.getCellRangeByPosition(0, 0, 4, ROWS)
            descriptor = table.createFilterDescriptor(True)
            descriptor.ContainsHeader = True
            field = TableFilterField()
            field.Field, field.Operator, field.IsNumeric, field.StringValue = 4, EQUAL, False, "nostock"
            descriptor.setFilterFields((field,))
            table.filter(descriptor)
            document.CurrentController.select(sheet.getCellRangeByPosition(0, 1, sheet.Columns.Count - 1, ROWS))

            start = time.monotonic()
            self.xUITest.executeCommand(".uno:DeleteRows")
            sheet.getCellByPosition(0, 0).getString()  # waits for the command to finish
            elapsed = time.monotonic() - start
            print("Delete filtered rows: %.1f s" % elapsed)

            kept = [i for i in range(ROWS) if not rejected(i)]
            expected = (header,) + tuple((float(i), i * 3.0, i * 6.0, i * 3.0, "ok") for i in kept)
            self.assertEqual(expected, sheet.getCellRangeByPosition(0, 0, 4, len(kept)).getDataArray())
            self.assertEqual("", sheet.getCellByPosition(0, len(kept) + 1).getString())
            self.assertEqual(sum(i * 3.0 for i in kept), lookup.getCellByPosition(2, 0).getValue())
            self.assertEqual(60.0, lookup.getCellByPosition(1, 2).getValue())  # key 20 is still there
            self.assertNotEqual(0, lookup.getCellByPosition(1, 1).getError())  # key 10 was deleted
            self.assertEqual("=B%d*2" % (len(kept) + 1), sheet.getCellByPosition(2, len(kept)).getFormula())
            total_after = sum(i * 3.0 for i in kept)
            self.check_second_level(lookup, total_after, False)
            for key in (0, 5000, ROWS - 20):  # above the first deleted row, in the middle, the last row
                self.check_dependents_follow(document, kept.index(key) + 1, key)
            self.assertLess(elapsed, LIMIT, "Deleting the filtered rows took %.1f s" % elapsed)

            # One undo step gives everything back, and one redo step deletes the rows again.
            self.xUITest.executeCommand(".uno:Undo")
            self.assertEqual(before, sheet.getCellRangeByPosition(0, 0, 4, ROWS).getDataArray())
            self.assertEqual(30.0, lookup.getCellByPosition(1, 1).getValue())
            self.check_second_level(lookup, total_before, True)
            self.xUITest.executeCommand(".uno:Redo")
            self.assertEqual(expected, sheet.getCellRangeByPosition(0, 0, 4, len(kept)).getDataArray())
            self.assertNotEqual(0, lookup.getCellByPosition(1, 1).getError())
            self.check_second_level(lookup, total_after, False)
            self.check_dependents_follow(document, kept.index(5000) + 1, 5000)

            # After the undo the formulas still follow their sources, on the rows that came back too.
            self.xUITest.executeCommand(".uno:Undo")
            self.assertEqual(before, sheet.getCellRangeByPosition(0, 0, 4, ROWS).getDataArray())
            self.check_second_level(lookup, total_before, True)
            for key in (0, 10, ROWS - 10):
                self.check_dependents_follow(document, key + 1, key)

    def filter_and_select(self, document, sheet, last_column, rows, field_index):
        """Shows only the "nostock" rows of the table and selects them as whole rows."""
        table = sheet.getCellRangeByPosition(0, 0, last_column, rows)
        descriptor = table.createFilterDescriptor(True)
        descriptor.ContainsHeader = True
        field = TableFilterField()
        field.Field, field.Operator, field.IsNumeric, field.StringValue = field_index, EQUAL, False, "nostock"
        descriptor.setFilterFields((field,))
        table.filter(descriptor)
        document.CurrentController.select(sheet.getCellRangeByPosition(0, 1, sheet.Columns.Count - 1, rows))

    def test_delete_separate_columns(self):
        rows, columns, deleted = 30, 12, (2, 4, 6, 7)  # three separate spans of columns
        with self.ui_test.create_doc_in_start_center("calc") as document:
            sheet = document.Sheets.getByIndex(0)
            data = tuple(tuple((c + 1) * 100.0 + r for c in range(columns)) for r in range(rows))
            sheet.getCellRangeByPosition(0, 0, columns - 1, rows - 1).setDataArray(data)
            sheet.getCellRangeByPosition(columns, 0, columns, rows - 1).setFormulaArray(tuple(
                ("=SUM(A%d:L%d)" % (r, r),) for r in range(1, rows + 1)))
            document.Sheets.insertNewByName("Lookup", 1)
            lookup = document.Sheets.getByIndex(1)
            # B1 and D1 read formulas, and no reference of theirs changes when the columns go
            lookup.getCellRangeByPosition(0, 0, 3, 0).setFormulaArray(
                (("=SUM($Sheet1.$A$1:$L$%d)" % rows, "=A1*2", "=SUM($Sheet1.$1:$1)", "=C1+1"),))
            kept = [c for c in range(columns) if c not in deleted]
            after = tuple(tuple(row[c] for c in kept) for row in data)

            def check(table, last_column):
                self.assertEqual(table, sheet.getCellRangeByPosition(0, 0, last_column, rows - 1).getDataArray())
                total, first_row = sum(map(sum, table)), sum(table[0])
                for r in (0, rows - 1):
                    self.assertEqual(sum(table[r]), sheet.getCellByPosition(last_column + 1, r).getValue())
                self.assertEqual(((total, total * 2, first_row * 2, first_row * 2 + 1),),
                                 lookup.getCellRangeByPosition(0, 0, 3, 0).getDataArray())

            check(data, columns - 1)
            ranges = document.createInstance("com.sun.star.sheet.SheetCellRanges")
            for c in deleted:
                ranges.addRangeAddress(sheet.Columns.getByIndex(c).getRangeAddress(), False)
            document.CurrentController.select(ranges)
            self.xUITest.executeCommand(".uno:DeleteColumns")
            check(after, len(kept) - 1)
            self.assertEqual("", sheet.getCellByPosition(len(kept) + 1, 0).getString())
            self.xUITest.executeCommand(".uno:Undo")
            check(data, columns - 1)
            self.xUITest.executeCommand(".uno:Redo")
            check(after, len(kept) - 1)
            # the formulas still follow their sources
            sheet.getCellByPosition(0, 0).setValue(data[0][0] + 1000)
            self.assertEqual(sum(after[0]) + 1000, sheet.getCellByPosition(len(kept), 0).getValue())
            self.assertEqual((sum(map(sum, after)) + 1000) * 2, lookup.getCellByPosition(1, 0).getValue())

    def test_automatic_calculation_off(self):
        # Nothing is calculated by the deletion; the next recalculation gives every formula its new result.
        rows = 300
        with self.ui_test.create_doc_in_start_center("calc") as document:
            sheet = document.Sheets.getByIndex(0)
            sheet.getCellRangeByPosition(0, 0, 1, rows).setDataArray(
                (("Value", "Reason"),) + tuple((i * 3.0, "nostock" if rejected(i) else "ok") for i in range(rows)))
            sheet.getCellRangeByPosition(2, 1, 2, rows).setFormulaArray(tuple(
                ("=A%d*2" % r,) for r in range(2, rows + 2)))
            document.Sheets.insertNewByName("Lookup", 1)
            lookup = document.Sheets.getByIndex(1)
            lookup.getCellRangeByPosition(0, 0, 3, 0).setFormulaArray(
                (("=SUM($Sheet1.$C$2:$C$%d)" % (rows + 1), "=A1*2", "=SUM($Sheet1.$A:$A)", "=C1+1"),))
            total = sum(i * 3.0 for i in range(rows))
            self.assertEqual(((total * 2, total * 4, total, total + 1),),
                             lookup.getCellRangeByPosition(0, 0, 3, 0).getDataArray())
            document.enableAutomaticCalculation(False)
            self.filter_and_select(document, sheet, 1, rows, 1)

            self.xUITest.executeCommand(".uno:DeleteRows")
            sheet.getCellByPosition(0, 0).getString()  # waits for the command to finish

            self.assertFalse(document.isAutomaticCalculationEnabled())
            document.calculate()
            kept = [i for i in range(rows) if not rejected(i)]
            total = sum(i * 3.0 for i in kept)
            self.assertEqual(tuple((i * 3.0, "ok", i * 6.0) for i in kept),
                             sheet.getCellRangeByPosition(0, 1, 2, len(kept)).getDataArray())
            self.assertEqual(((total * 2, total * 4, total, total + 1),),
                             lookup.getCellRangeByPosition(0, 0, 3, 0).getDataArray())
            self.xUITest.executeCommand(".uno:Undo")
            self.assertFalse(document.isAutomaticCalculationEnabled())
            document.calculate()
            total = sum(i * 3.0 for i in range(rows))
            self.assertEqual(((total * 2, total * 4, total, total + 1),),
                             lookup.getCellRangeByPosition(0, 0, 3, 0).getDataArray())

    def test_saved_file_has_the_new_results_on_other_sheets(self):
        # An .ods file is saved by copying the stored XML of every sheet that did not change since it was loaded.
        # The sheet reading the deleted rows did change, although nobody looked at it before saving.
        rows = 200
        with tempfile.TemporaryDirectory() as tmp:
            first, second = Path(tmp, "first.ods").as_uri(), Path(tmp, "second.ods").as_uri()
            with self.ui_test.create_doc_in_start_center("calc") as document:
                sheet = document.Sheets.getByIndex(0)
                sheet.getCellRangeByPosition(0, 0, 1, rows).setDataArray(
                    (("Value", "Reason"),) + tuple((i * 3.0, "nostock" if rejected(i) else "ok") for i in range(rows)))
                document.Sheets.insertNewByName("Lookup", 1)
                # no reference on the other sheet changes when the rows go
                sheet.getCellByPosition(3, 0).setFormula("=SUM(A2:A%d)" % (rows + 1))
                document.Sheets.getByIndex(1).getCellRangeByPosition(0, 0, 1, 0).setFormulaArray(
                    (("=$Sheet1.$D$1*2", "=SUM($Sheet1.$A:$A)+1"),))
                document.storeToURL(first, ())
            desktop = self.ui_test.get_desktop()
            document = desktop.loadComponentFromURL(first, "_default", 0, mkPropertyValues({"OnMainThread": True}))
            try:
                sheet = document.Sheets.getByIndex(0)
                table = sheet.getCellRangeByPosition(0, 0, 1, rows)
                descriptor = table.createFilterDescriptor(True)
                descriptor.ContainsHeader = True
                field = TableFilterField()
                field.Field, field.Operator, field.IsNumeric, field.StringValue = 1, EQUAL, False, "nostock"
                descriptor.setFilterFields((field,))
                table.filter(descriptor)
                document.CurrentController.select(sheet.getCellRangeByPosition(0, 1, sheet.Columns.Count - 1, rows))
                self.xUITest.executeCommand(".uno:DeleteRows")
                sheet.getCellByPosition(0, 0).getString()  # waits for the command to finish
                document.storeToURL(second, ())
            finally:
                document.close(True)
            document = desktop.loadComponentFromURL(second, "_default", 0, mkPropertyValues({"OnMainThread": True}))
            try:
                total = sum(i * 3.0 for i in range(rows) if not rejected(i))
                self.assertEqual(((total * 2, total + 1),),
                                 document.Sheets.getByIndex(1).getCellRangeByPosition(0, 0, 1, 0).getDataArray())
            finally:
                document.close(True)

# vim: set shiftwidth=4 softtabstop=4 expandtab:
