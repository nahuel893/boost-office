# Calc: an index for COUNTIF, SUMIF and the *IFS functions

Status on 2026-12-25: implemented on the branch `perf/countifs-sorted-cache`, measured, and checked with a real
workbook. Not merged.

## The problem

Every COUNTIF, SUMIF, COUNTIFS, SUMIFS... read all the cells of each criteria range. 10,000 formulas on 10,000 rows
are 100 million comparisons for each criterion.

LibreOffice has a cache for this, `ScSortedRangeCache`, but `CanBeUsedForSorterCache()` in
`sc/source/core/data/queryiter.cxx` returns false for every query, because its binary search on texts gave wrong
results (tdf#151958).

## The fix

`ScQueryIndex` (`sc/inc/queryindex.hxx`) is an index of one column range, shared by all the formulas and threads that
query it:

- Numbers are sorted. The ones near the queried number are compared one by one with `rtl::math::approxEqual()`, as the
  original code does.
- Texts are in a hash map by the identity of their case insensitive shared string, which is what the original code
  compares. No collator and no order of texts, so the problem of tdf#151958 cannot happen.

The index is forgotten when a cell of its range changes (it listens to the range), and all of them are when rows,
columns or sheets move, since they are kept by address.

## Measurements

10,000 formulas on 10,000 rows of made up data, best and worst of three runs, 4 cores, release build:

| Formula | Before | After |
|---|---|---|
| COUNTIF, text | 2.2 to 2.3 s | 19 to 23 ms |
| COUNTIF, number | 3.9 s | 8 to 15 ms |
| COUNTIF, `>` | 3.2 to 3.4 s | 47 to 56 ms |
| SUMIF, text | 5.8 to 7.4 s | 57 to 59 ms |
| COUNTIFS, text and a date range | 10.5 to 10.9 s | 151 to 180 ms |
| SUMIFS, text and number | 6.7 to 16.1 s | 140 to 160 ms |
| COUNTIF, range that grows (`A$1:A5`) | 1.0 to 1.1 s | 1.0 s |

The results are the same.

### Real workbook

[Online Retail](https://archive.ics.uci.edu/dataset/352/online+retail) of UCI: an .xlsx with 541,909 sales, whose product
codes are partly numbers and partly texts, some in both upper and lower case. A report with 407 of its products, one run
of each, 3 cores:

| Formula, 407 copies | Before | After (makes the index too) |
|---|---|---|
| COUNTIF, code | 48.8 s | 1.3 s |
| SUMIF, code | 62.0 s | 1.0 s |
| AVERAGEIF, code | 56.8 s | 1.1 s |
| SUMIFS, code and country | 77.7 s | 1.6 s |
| SUMIFS, code and price `>` | 55.9 s | 1.5 s |
| COUNTIFS, code and dates | 60.5 s | 1.3 s |
| COUNTIF, description | 4.9 s | 0.3 s |
| COUNTIF, price `>` | 6.4 s | 0.1 s |

With all 4,070 products, each formula takes 0.3 to 4.0 s with the index.

- The 407 products give the same values with and without the index.
- The 4,070 products give the same values as a calculation in Python from the cells of the file.
- COUNTIF and SUMIF of 68 products are the same with and without the index after editing 200 codes, deleting 20,001 rows
  and inserting 100.

This check is not in the repository, as it needs the file and takes minutes.

## When it is not used

The cells are read as before for:

- a formula that is not in a group of at least 10 equal formulas in a column, or a range whose rows are relative;
- wildcards, regular expressions, `<>`, criteria for empty cells, texts with `<` or `>`, and texts when the document does
  not search for whole cells;
- documents with iterations on, and MULTIPLE.OPERATIONS.

VLOOKUP, MATCH and the like do not use it yet.

## Tests

`CppunitTest_sc_ucalc_queryindex` calculates each criterion in a group, which uses the index, and in formulas alone,
which do not, and compares them; also after editing cells and after inserting, moving and deleting rows, columns and
sheets. These pass too: `sc_ucalc` and its `formula`, `formula2`, `parallelism`, `sharedformula`, `sort`, `copypaste` and
`range` suites, `sc_statistical_functions_test`, `sc_mathematical_functions_test` and `sc_subsequent_filters_test4` (the
test of tdf#151958).
