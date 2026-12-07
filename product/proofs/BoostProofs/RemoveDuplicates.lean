import BoostProofs.Ranges

/-!
# Remove Duplicates: the search and the deletions

A model of `ScTabViewShell::HandleDuplicateRecordsRemove` and its `SeenRecords`
helper in `sc/source/ui/view/tabvwsh4.cxx`.

| C++                                             | Lean                    |
|-------------------------------------------------|-------------------------|
| a record (a row or a column at the checked entries) | a value of `α`      |
| `SeenRecords::Equal`                            | `eqv`                   |
| `SeenRecords::Hash`                             | `h`                     |
| the old search: compare with every unique record before | `marksSpec`     |
| `SeenRecords::isDuplicate` on `std::unordered_set` | `marksHash`          |
| the `while (nRow < lRows)` loop building `aDelRanges` | `loop`, `step`    |
| `aDelRanges.back().EndRow++`                    | `extendLast`            |
| the `removeRange(rRange, CellDeleteMode_UP)` loop | `applyAll`            |

What the model abstracts away:

* `uno::Any` equality and `o3tl::hash_combine`. They are the parameters `eqv`
  and `h`; the theorem needs `eqv x y → h x = h y` and nothing else.
* `std::unordered_set` is a table of buckets: a record is searched only in the
  bucket of its hash. Growth and the bucket count are left out.
* A range is `(first row, number of rows)`; C++ keeps `(StartRow, EndRow)`, so
  `EndRow++` is the length plus one. Rows count from the range's own first row
  (C++ adds `aRange.StartRow` to both ends).
* One list is one column of cells. `removeRange` deletes the same rows in every
  column of the range, so each column behaves like this list.
* Duplicate columns run the same loop with rows and columns swapped.

Results:

* `marksHash_eq_marksSpec`: the hash search flags the same records as the old
  search, when equal records hash alike.
* `marksHash_needs_compatible_hash`: without that condition it does not.
* `marksSpec_first`: the first record is never a duplicate, so `back()` is
  never called on an empty `aDelRanges`.
* `removeDuplicates_with_header`, `removeDuplicates_without_header`: deleting
  the ranges the loop builds, in order, leaves the records that are not
  flagged, in order.
-/

namespace BoostProofs

variable {α : Type}

/-! ## The search -/

/-- The old search: a record is a duplicate when it equals a record kept before it. -/
def marksSpec (eqv : α → α → Bool) : List α → List α → List Bool
  | [], _ => []
  | x :: xs, seen =>
    if seen.any (eqv x) then true :: marksSpec eqv xs seen
    else false :: marksSpec eqv xs (x :: seen)

/-- `std::unordered_set::insert`: the record is searched in the bucket of its hash only. -/
def marksHash (eqv : α → α → Bool) (h : α → Nat) : List α → (Nat → List α) → List Bool
  | [], _ => []
  | x :: xs, table =>
    if (table (h x)).any (eqv x) then true :: marksHash eqv h xs table
    else false :: marksHash eqv h xs (fun k => if k = h x then x :: table k else table k)

/-- Searching the bucket finds what searching everything finds. -/
theorem any_bucket (eqv : α → α → Bool) (h : α → Nat)
    (compatible : ∀ x y, eqv x y = true → h x = h y) (x : α) (seen : List α) :
    (seen.filter (fun y => h y = h x)).any (eqv x) = seen.any (eqv x) := by
  induction seen with
  | nil => rfl
  | cons y ys ih =>
    by_cases hy : h y = h x
    · simp [hy, ih]
    · have : eqv x y = false := by
        cases he : eqv x y with
        | false => rfl
        | true => exact absurd (compatible x y he).symm hy
      simp [hy, ih, this]

theorem marksHash_eq_marksSpec_aux (eqv : α → α → Bool) (h : α → Nat)
    (compatible : ∀ x y, eqv x y = true → h x = h y) (xs seen : List α) (table : Nat → List α)
    (inv : ∀ k, table k = seen.filter (fun y => h y = k)) :
    marksHash eqv h xs table = marksSpec eqv xs seen := by
  induction xs generalizing seen table with
  | nil => rfl
  | cons x xs ih =>
    have hb : (table (h x)).any (eqv x) = seen.any (eqv x) := by
      rw [inv (h x)]; exact any_bucket eqv h compatible x seen
    simp only [marksHash, marksSpec, hb]
    split
    · rw [ih seen table inv]
    · rw [ih (x :: seen)]
      intro k
      by_cases hk : k = h x
      · simp [hk, inv]
      · have : ¬ h x = k := fun e => hk e.symm
        simp [hk, inv, this]

/-- The hash search flags the same records as the old search. -/
theorem marksHash_eq_marksSpec (eqv : α → α → Bool) (h : α → Nat)
    (compatible : ∀ x y, eqv x y = true → h x = h y) (xs : List α) :
    marksHash eqv h xs (fun _ => []) = marksSpec eqv xs [] :=
  marksHash_eq_marksSpec_aux eqv h compatible xs [] _ (fun _ => rfl)

/-- Equal records must hash alike: here all records are equal and each has its own hash, and the
second one is not found. It is why `hashValue` gives 0 and -0 the same hash. -/
theorem marksHash_needs_compatible_hash :
    marksHash (fun _ _ => true) id [0, 1] (fun _ => []) ≠ marksSpec (fun _ _ => true) [0, 1] [] := by
  decide

/-- The first record is never a duplicate. -/
theorem marksSpec_first (eqv : α → α → Bool) (x : α) (xs : List α) :
    ∃ fs, marksSpec eqv (x :: xs) [] = false :: fs :=
  ⟨marksSpec eqv xs [x], by simp [marksSpec]⟩

/-! ## The loop that builds `aDelRanges` -/

/-- The variables of the loop. -/
structure St where
  /-- `aDelRanges` -/
  ranges : List (Nat × Nat)
  /-- `nDeleteCount` -/
  deleted : Nat
  /-- `nPrevRowDeleted` -/
  prev : Int
  /-- `nRow` -/
  row : Nat

/-- `aDelRanges.back().EndRow++`. On an empty vector C++ has undefined behavior; the model leaves
the vector empty, and the theorems show the case does not happen. -/
def extendLast (rs : List (Nat × Nat)) : List (Nat × Nat) :=
  match rs.reverse with
  | [] => []
  | (s, n) :: t => t.reverse ++ [(s, n + 1)]

theorem extendLast_append (rs : List (Nat × Nat)) (s n : Nat) :
    extendLast (rs ++ [(s, n)]) = rs ++ [(s, n + 1)] := by
  simp [extendLast]

/-- One pass of the loop body; `dup` is `aSeen.isDuplicate(nRow)`. -/
def step (st : St) (dup : Bool) : St :=
  if dup then
    { ranges :=
        if st.prev + 1 = (st.row : Int) then extendLast st.ranges
        else st.ranges ++ [(st.row - st.deleted, 1)]
      deleted := st.deleted + 1
      prev := st.row
      row := st.row + 1 }
  else { st with row := st.row + 1 }

def loop (flags : List Bool) (st : St) : St := flags.foldl step st

/-- The ranges of the loop, written without a vector that changes: `pos` is the place of the
current row among the rows kept so far, `run` the length of the run of duplicates that is open. -/
def runs : List Bool → Nat → Nat → List (Nat × Nat)
  | [], _, 0 => []
  | [], pos, n + 1 => [(pos, n + 1)]
  | true :: fs, pos, n => runs fs pos (n + 1)
  | false :: fs, pos, 0 => runs fs (pos + 1) 0
  | false :: fs, pos, n + 1 => (pos, n + 1) :: runs fs (pos + 1) 0

/-- The loop builds `runs`. With no run open the last deleted row is not the row before; with a
run open it is, and the run is the last range. -/
theorem loop_ranges (flags : List Bool) (st : St) (done : List (Nat × Nat)) (n : Nat)
    (hle : st.deleted ≤ st.row)
    (closed : n = 0 → st.ranges = done ∧ st.prev + 1 < (st.row : Int))
    (opened : 0 < n → st.ranges = done ++ [(st.row - st.deleted, n)] ∧ st.prev + 1 = (st.row : Int)) :
    (loop flags st).ranges = done ++ runs flags (st.row - st.deleted) n := by
  induction flags generalizing st done n with
  | nil =>
    cases n with
    | zero => simp [loop, runs, (closed rfl).1]
    | succ n => simp [loop, runs, (opened (Nat.succ_pos n)).1]
  | cons f fs ih =>
    cases f with
    | true =>
      have hpos : st.row + 1 - (st.deleted + 1) = st.row - st.deleted := by omega
      cases n with
      | zero =>
        obtain ⟨hr, hp⟩ := closed rfl
        have hne : ¬ st.prev + 1 = (st.row : Int) := by omega
        have := ih (step st true) done 1 (by simp [step]; omega)
          (by intro h; cases h)
          (by intro _; simp [step, hne, hr, hpos])
        simpa [loop, runs, step, hpos] using this
      | succ n =>
        obtain ⟨hr, hp⟩ := opened (Nat.succ_pos n)
        have := ih (step st true) done (n + 2) (by simp [step]; omega)
          (by intro h; cases h)
          (by intro _; simp [step, hp, hr, extendLast_append, hpos])
        simpa [loop, runs, step, hpos] using this
    | false =>
      have hpos : st.row + 1 - st.deleted = st.row - st.deleted + 1 := by omega
      cases n with
      | zero =>
        obtain ⟨hr, hp⟩ := closed rfl
        have := ih (step st false) done 0 (by simp [step]; omega)
          (by intro _; simp [step, hr]; omega)
          (by intro h; cases h)
        simpa [loop, runs, step, hpos] using this
      | succ n =>
        obtain ⟨hr, hp⟩ := opened (Nat.succ_pos n)
        have := ih (step st false) (done ++ [(st.row - st.deleted, n + 1)]) 0 (by simp [step]; omega)
          (by intro _; simp [step, hr]; omega)
          (by intro h; cases h)
        simpa [loop, runs, step, hpos, List.append_assoc] using this

/-! ## Deleting the ranges -/

/-- Deleting `runs` leaves the cells that are not flagged. `kept` are the cells kept so far and
`run` the cells of the open run of duplicates. -/
theorem applyAll_runs (flags : List Bool) (kept run xs : List α) (hlen : xs.length = flags.length) :
    applyAll (runs flags kept.length run.length) (kept ++ run ++ xs) = kept ++ keep xs flags := by
  induction flags generalizing kept run xs with
  | nil =>
    have hx : xs = [] := List.length_eq_zero_iff.mp hlen
    subst hx
    cases run with
    | nil => simp [runs, applyAll, keep]
    | cons r rs =>
      have := removeRange_mid kept (r :: rs) ([] : List α)
      simpa [runs, applyAll, keep] using this
  | cons f fs ih =>
    cases xs with
    | nil => cases hlen
    | cons x xs =>
      have hlen' : xs.length = fs.length := by simpa using hlen
      cases f with
      | true =>
        have := ih kept (run ++ [x]) xs hlen'
        simpa [runs, keep, List.append_assoc] using this
      | false =>
        cases run with
        | nil =>
          have := ih (kept ++ [x]) [] xs hlen'
          simpa [runs, keep, List.append_assoc] using this
        | cons r rs =>
          have hmid := removeRange_mid kept (r :: rs) (x :: xs)
          have := ih (kept ++ [x]) [] xs hlen'
          simp only [runs, List.length_cons, applyAll, List.foldl_cons, keep] at *
          rw [hmid]
          simpa [List.append_assoc] using this

/-- With a header row: the loop starts at row 1 and the header is never looked at. -/
theorem removeDuplicates_with_header (header : α) (data : List α) (flags : List Bool)
    (hlen : data.length = flags.length) :
    applyAll (loop flags ⟨[], 0, -1, 1⟩).ranges (header :: data) = header :: keep data flags := by
  have hr := loop_ranges flags ⟨[], 0, -1, 1⟩ [] 0 (by simp)
    (by intro _; simp) (by intro h; cases h)
  rw [hr]
  simpa using applyAll_runs flags [header] [] data hlen

/-- Without a header row: the loop starts at row 0. The first record is not a duplicate
(`marksSpec_first`), which is what keeps `back()` off an empty vector. -/
theorem removeDuplicates_without_header (first : α) (data : List α) (flags : List Bool)
    (hlen : data.length = flags.length) :
    applyAll (loop (false :: flags) ⟨[], 0, -1, 0⟩).ranges (first :: data)
      = first :: keep data flags := by
  have hstep : loop (false :: flags) ⟨[], 0, -1, 0⟩ = loop flags ⟨[], 0, -1, 1⟩ := by
    simp [loop, step]
  rw [hstep]
  exact removeDuplicates_with_header first data flags hlen

end BoostProofs
