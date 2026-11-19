# Calc: why deleting filtered rows and Remove Duplicates freeze, and the fixes

Status on 2026-11-18: the analysis and the measurements are done. The Remove Duplicates search fix is written and its
tests pass, but it is not merged. The one-pass deletion fix is designed, not implemented. Nothing here is in a release
yet.

## The symptom

On a workbook with one big sheet (75,000 rows, 53 columns, about 225,000 formula cells):

- Filtering a column, selecting the 309 visible rows and deleting them freezes Calc for many minutes, with automatic
  calculation on or off.
- Data > Remove Duplicates on 5 columns of a 24,000-row sheet freezes the same way.

## Measurements

Dev build, headless (`SAL_USE_VCLPLUGIN=svp`), automatic calculation off, on a copy of that workbook:

| Operation | Time |
|---|---|
| Delete 309 contiguous rows (one block) | 2.4 s |
| Delete 8 separate rows (one selection) | 21.2 s |
| Delete 20 separate rows (one selection) | 53.7 s |
| Delete 309 separate rows | about 14 min (extrapolated, about 2.6 s per span) |

The cost does not depend on how many rows are deleted. It depends on how many separate spans they form. A filter
makes the selected rows non-contiguous, so 309 filtered rows are up to 309 spans.

All four stack samples taken during the deletion were in the same place:

```
ScViewFunc::DeleteMulti > ScDocument::DeleteRow > ScDocument::UpdateReference > ScColumn::UpdateReference
  > ScFormulaCell::EndListeningTo > ScBroadcastAreaSlot::EndListeningArea > FindBroadcastArea (hash lookup)
```

## How the original code works

### Formula listening

Calc keeps the dependency graph as explicit registrations. Every formula cell is a listener (`SvtListener`) of what
it reads:

- a single-cell reference registers on that cell's broadcaster;
- a range reference registers on a broadcast area, kept in hash sets by `ScBroadcastAreaSlotMachine`
  (`sc/source/core/data/bcaslot.cxx`).

When a cell changes, its broadcaster tells the listeners to mark themselves dirty.

### Deleting one span: `ScDocument::DeleteRow`

`sc/source/core/data/document.cxx:1461`. For one span of rows it:

1. deletes the broadcast areas inside the span and shifts the ones below it (`DelBroadcastAreasInRange`,
   `UpdateBroadcastAreas`);
2. runs `UpdateReference` over the formulas of the whole document, which adjusts every reference that points at or
   below the span;
3. for every formula group that moved or whose references changed, calls `EndListeningTo` on each cell of the group
   and flags it as needing listening (`UpdateRefOnNonCopy::updateRefOnShift`,
   `sc/source/core/data/column.cxx:2039`);
4. deletes the cells and shifts the rest up (`ScTable::DeleteRow`);
5. registers every flagged cell again (`StartNeededListeners`).

Step 3 tears the listeners down even when the references did not change, because the cell itself moved. The code
carries an upstream note about it (tdf#129396): "investigate if that could be short-cut to avoid all the
EndListeningTo() / StartListeningTo() overhead".

### Deleting a multi-selection: `ScViewFunc::DeleteMulti`

`sc/source/ui/view/viewfunc.cxx:2017`. It collects the marked row spans (filtered rows are unmarked first), copies
the undo data once, then loops over the spans bottom-up and calls `ScDocument::DeleteRow` once per span. Every
iteration repeats steps 1 to 5 above for all the formulas, although almost nothing changes between two spans.

### Remove Duplicates: `ScTabViewShell::HandleDuplicateRecordsRemove`

`sc/source/ui/view/tabvwsh4.cxx:2058`. Two separate costs:

- **Search.** `lcl_CheckInArrayRows` compares each row with every unique row found so far, column by column.
- **Deletion.** It forces automatic calculation on, then calls `removeRange` once per run of duplicate rows. Each
  call is a full deletion pass like the one above, with its own undo record.

## Complexity

- `F`: formula cells that move or reference what moves (about 225,000 here).
- `r`: references per formula.
- `k`: separate spans in the selection.
- `n`: rows in the Remove Duplicates range; `c`: compared columns; `d`: runs of duplicate rows.

| Operation | Original | With the fixes |
|---|---|---|
| Delete one block of rows | O(F·r) | unchanged |
| Delete k separate spans | O(k·F·r) | O(F·r) once, plus k reference-only passes |
| Remove Duplicates, search | O(n²·c) | O(n·c) expected |
| Remove Duplicates, deletion | O(d·F·r) | O(F·r) once, plus d reference-only passes |

Each listener removal or registration is an O(1) average hash operation. The freeze comes from the count: 309 spans
times 225,000 formulas is about 70 million removals and as many registrations, each a cache miss.

## Fix 1: Remove Duplicates search (written, not merged)

Replaces `lcl_CheckInArrayRows` and `lcl_CheckInArrayCols` with a `SeenRecords` class in `tabvwsh4.cxx`: an
`std::unordered_set` of record indexes whose hash and equality read the compared values straight from the data
array.

- The hash agrees with `uno::Any` equality, which is what the original compared with: numbers hash as `double` with
  0 and -0 alike, strings by `OUString::hashCode`. A number and the text of that number stay different, as before.
- The data array is read through const access. Non-const `Sequence::operator[]` copies the sequence.
- The per-row copy into a `aUnionArray` of unique records is gone.

Tests (`sc/qa/uitest/calc_tests/removeDuplicatesLarge.py`): 20,000 rows with a lookup sheet reading them, checking
the remaining data, the lookup results and that one Undo restores everything; and a small case pinning that values
equal across types stay apart. The original took 44.4 s on the large case. Both tests pass with the fix. The time
with the fix has not been measured yet.

This fix alone does not end the freeze on a workbook with many formulas: the deletion half still does one full pass
per run of duplicates.

## Fix 2: delete all spans in one listening pass (designed, not implemented)

When a deletion has more than one span:

1. switch automatic calculation off for the whole operation, so no formula is interpreted while nothing listens;
2. end the listening of every formula cell once, with its current, still correct references;
3. set `ScDocument::SetNoListening(true)`, which makes `ScFormulaCell::StartListeningTo` and `EndListeningTo` return
   early, and run the existing per-span loop. Each pass then only adjusts references and moves cells;
4. clear the flag and call `ScDocument::StartAllListeners()` once;
5. restore automatic calculation.

`SetNoListening` followed by a full restart of the listeners is the pattern `ScDocument::MoveTab` and `CopyTab`
already use. The planned shape is one RAII guard next to `sc::AutoCalcSwitch` (`sc/inc/scopetools.hxx`), used by
`ScViewFunc::DeleteMulti` and by the Remove Duplicates deletion loop. A deletion with a single span keeps the
original code path.

Open points to settle while implementing:

- `StartAllListeners` registers cell by cell. The normal path registers formula groups as groups
  (`SharedFormulaUtil::startListeningAsGroup`). The restart must keep group listening, or later recalculation gets
  slower.
- Listeners that are not formula cells (charts, conditional formats, validations) are outside the guard and must
  behave as in the per-span path.
- The risk is a formula left without a listener: it would silently stop recalculating. The tests must edit cells
  after the deletion and after Undo, and check that dependent formulas on the same sheet and on other sheets follow.

## Not planned yet

Lowering the 2.4 s of a single deletion means not tearing the listeners down for cells that only moved (the
tdf#129396 note). It changes the core listening rules for every row and column shift, so it is left for later.

## Workaround without the fix

Sort the sheet so the rows to delete are contiguous, then delete them as one block: one pass, about 2.5 s on the
workbook above.
