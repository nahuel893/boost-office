# Lean proofs of Boost Office algorithms

Models of algorithms this fork adds to LibreOffice, with machine-checked proofs of what they compute. Each file
names the C++ it follows, maps the C++ names to the Lean ones and lists what the model leaves out.

| File | C++ | Proved |
|---|---|---|
| `BoostProofs/Ranges.lean` | shared | deleting a range and shifting the rest |
| `BoostProofs/RemoveDuplicates.lean` | `SeenRecords` and `HandleDuplicateRecordsRemove` in `sc/source/ui/view/tabvwsh4.cxx` | the hash search flags the same records as the old search; deleting the ranges the loop builds leaves the records that are not flagged |
| `BoostProofs/DeleteMulti.lean` | the deletion loop of `ScViewFunc::DeleteMulti` in `sc/source/ui/view/viewfunc.cxx` | deleting the marked spans bottom-up leaves the rows that are not marked |

## Check

Lean comes from [elan](https://github.com/leanprover/elan); the version is in `lean-toolchain`. There are no
dependencies, so nothing is downloaded.

```sh
cd product/proofs
PATH="$HOME/.elan/bin:$PATH" lake build
```

The build fails if a proof does not hold. No file uses `sorry`, `axiom` or `native_decide`.

## What a proof here means

A proof is about the Lean model. The model follows the C++ step by step, but nothing checks the two against each
other: a change to the C++ needs the same change to the model. The tests in `sc/qa` run the real code. Side effects
of the engine (formula listening, reference updates, undo, painting) are not modelled.
