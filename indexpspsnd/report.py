# -*- coding: utf-8 -*-
"""Structured validation report."""

import json


class Report(object):
    def __init__(self, sections, samples, problems):
        self.sections = sections
        self.samples = samples
        self.problems = list(problems)

    @property
    def ok(self):
        return not self.problems

    def to_dict(self):
        return {"ok": self.ok, "sections": self.sections,
                "samples": self.samples, "problems": self.problems}

    def to_json(self, indent=2):
        return json.dumps(self.to_dict(), ensure_ascii=False, indent=indent)

    def __repr__(self):
        return "Report(ok=%s, sections=%d, samples=%d, problems=%d)" % (
            self.ok, self.sections, self.samples, len(self.problems))


def validate(ps):
    """Run structural checks and return a Report."""
    d = ps.check()
    return Report(d.get("sections", 0), d.get("samples", 0),
                  d.get("problems", []))
