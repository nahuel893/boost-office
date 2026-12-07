/-!
# Deleting ranges from a list

The shared ground of the two deletion algorithms. A column of cells (or a row
of them) is a `List α`. Deleting a range and shifting the rest up or left is
`removeRange`; a run of deletions done one after the other is `applyAll`.
`keep` is what the result must be: the cells whose flag is `false`, in order.
-/

namespace BoostProofs

variable {α : Type}

/-- The list after deleting `n` cells from position `s`; the cells behind move up. -/
def removeRange (l : List α) (s n : Nat) : List α := l.take s ++ l.drop (s + n)

/-- The deletions `(first cell, number of cells)` done one after the other. -/
def applyAll (rs : List (Nat × Nat)) (l : List α) : List α :=
  rs.foldl (fun acc r => removeRange acc r.1 r.2) l

/-- The cells whose flag is `false`. -/
def keep : List α → List Bool → List α
  | [], _ => []
  | xs, [] => xs
  | x :: xs, false :: fs => x :: keep xs fs
  | _ :: xs, true :: fs => keep xs fs

@[simp] theorem keep_nil_flags (xs : List α) : keep xs [] = xs := by
  cases xs <;> rfl

theorem applyAll_append (rs ss : List (Nat × Nat)) (l : List α) :
    applyAll (rs ++ ss) l = applyAll ss (applyAll rs l) := by
  simp [applyAll, List.foldl_append]

/-- Deleting the middle part of `a ++ b ++ c`. -/
theorem removeRange_mid (a b c : List α) :
    removeRange (a ++ b ++ c) a.length b.length = a ++ c := by
  simp [removeRange, List.drop_append]

end BoostProofs
