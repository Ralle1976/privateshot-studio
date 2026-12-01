## Summary
- Closes #<issue-number>
- Short description of the change and why it is needed.

## Verification
- [ ] `python scripts/check_public_hygiene.py` passed (`0 findings`)
- [ ] `python -m ruff check .` and `python -m mypy` passed
- [ ] `python build_native.py` and `python benchmarks/build_bench.py` passed (if touching C++/build/models)
- [ ] `python -m pytest tests/ -v` passed

## Privacy & Governance Checklist
- [ ] Commits are DCO signed off (`git commit -s`)
- [ ] No real PII, real screenshots, secrets, private IPs, or absolute local paths
- [ ] No large/third-party model weights or compiled binaries added to Git
- [ ] Preserves 0 network DLLs in `PrivateShot.exe` IAT and shared burn path
