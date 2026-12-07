import BoostProofs.Ranges

/-!
# Deleting a multi-selection of rows, bottom-up

A model of the deletion loop of `ScViewFunc::DeleteMulti` in
`sc/source/ui/view/viewfunc.cxx`, which `ScUndoDeleteMulti::Redo` repeats.

| C++                                                  | Lean       |
|------------------------------------------------------|------------|
| the marked rows (a filter shows them)                | `flags`    |
| `aSpans`: the runs of marked rows, top to bottom     | `spans`    |
| the loop from `aSpans.rbegin()` calling `DeleteRow`  | `applyAll (spans …).reverse` |

What the model abstracts away:

* `aSpans` comes from `ScMarkData::GetMarkedRowSpans`. The model takes its
  contract as given: the maximal runs of marked rows, in ascending order. `spans`
  builds exactly those from the flags.
* A span is `(first row, number of rows)`; C++ keeps `(mnStart, mnEnd)`.
* One list is one column of cells; `DeleteRow` shifts every column alike.
* Formula listening (`sc::ListeningPause`), reference updates and undo are not
  modelled. They are covered by the tests in `sc/qa`.

Result: `deleteMulti`: deleting the spans from the last to the first leaves
the rows that are not marked, in order. No span needs its rows shifted, as
every deletion happens below the spans still to delete.
-/

namespace BoostProofs

variable {α : Type}

/-- The maximal runs of flagged rows, top to bottom, in the rows' own numbers. `row` is the first
row of the open run, or the current row when no run is open; `n` is the open run's length. -/
def spans : List Bool → Nat → Nat → List (Nat × Nat)
  | [], _, 0 => []
  | [], row, n + 1 => [(row, n + 1)]
  | true :: fs, row, n => spans fs row (n + 1)
  | false :: fs, row, 0 => spans fs (row + 1) 0
  | false :: fs, row, n + 1 => (row, n + 1) :: spans fs (row + n + 2) 0

/-- `above` are the rows before the open run: later deletions leave them alone. -/
theorem applyAll_spans_reverse (flags : List Bool) (above run xs : List α)
    (hlen : xs.length = flags.length) :
    applyAll (spans flags above.length run.length).reverse (above ++ run ++ xs)
      = above ++ keep xs flags := by
  induction flags generalizing above run xs with
  | nil =>
    have hx : xs = [] := List.length_eq_zero_iff.mp hlen
    subst hx
    cases run with
    | nil => simp [spans, applyAll, keep]
    | cons r rs =>
      have := removeRange_mid above (r :: rs) ([] : List α)
      simpa [spans, applyAll, keep] using this
  | cons f fs ih =>
    cases xs with
    | nil => cases hlen
    | cons x xs =>
      have hlen' : xs.length = fs.length := by simpa using hlen
      cases f with
      | true =>
        have := ih above (run ++ [x]) xs hlen'
        simpa [spans, keep, List.append_assoc] using this
      | false =>
        cases run with
        | nil =>
          have := ih (above ++ [x]) [] xs hlen'
          simpa [spans, keep, List.append_assoc] using this
        | cons r rs =>
          have hbelow := ih (above ++ (r :: rs) ++ [x]) [] xs hlen'
          have hmid := removeRange_mid above (r :: rs) (x :: keep xs fs)
          have hrow : (above ++ (r :: rs) ++ [x]).length = above.length + rs.length + 2 := by
            simp; omega
          rw [hrow] at hbelow
          simp only [spans, List.length_cons, List.reverse_cons, applyAll_append, keep]
          simp only [List.append_assoc, List.cons_append, List.nil_append, List.length_nil] at hbelow
          simp only [List.append_assoc, List.cons_append]
          rw [hbelow]
          simpa [applyAll, List.append_assoc] using hmid

/-- Deleting the marked spans from the last to the first leaves the rows that are not marked. -/
theorem deleteMulti (rows : List α) (flags : List Bool) (hlen : rows.length = flags.length) :
    applyAll (spans flags 0 0).reverse rows = keep rows flags := by
  simpa using applyAll_spans_reverse flags [] [] rows hlen

end BoostProofs
