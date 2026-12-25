# TODO

The 2027 plan: scope, milestones and how a milestone runs. **Task status lives in Obsidian**, in the
*Caldera Renderer — Development Roadmap* base: one note per `CLR-N` ticket with `Status`,
`Milestone`, `Priority` and `Est. Hours`. Long-term phases are in `ROADMAP.md`, which is not used
for planning in 2027.

## Caldera 2027 — scope

**Goal:** a graphics/engine programmer who finds and removes CPU and GPU bottlenecks and shows the
numbers. In a sample of 39 open graphics/engine postings (Oct 2026), performance was in the
requirements or duties of 34, multithreading was the most frequent requirement (16), and named
rendering techniques were rare (TAA: 0). Every milestone therefore carries a low-level focus.

**Final demo (Dec 2027):** Sponza (Khronos glTF Sample Models) with hundreds of point lights, a
free camera, an ImGui toggle per technique, a per-pass ms table from GPU timestamps / Tracy, and a
README with a frame breakdown.

The table names each milestone's headline items in working order; the full list is the `Milestone`
property in Obsidian.

| Milestone | Target | Items | Low-level focus |
|---|---|---|---|
| **A** | Nov 2026 – Jan 24, 2027 | CLR-50 Multi-mesh scene loading, CLR-49 Camera, CLR-14 PBR, CLR-51 HDR + tonemapping, CLR-60 macOS support | CPU caches and data layout: lay out the CLR-50 scene data for the cache and measure the difference |
| **B** | Jan 25 – Mar 14 | CLR-17 GPU culling + stream compaction together with CLR-48 Sync audit, CLR-16 Shadow mapping, CLR-13 Transient resources | Bistro frame before and after culling; barrier cost and memory aliasing, measured |
| **C** | Mar 15 – May 30 | CLR-11 Topological sort, CLR-52 Deferred, CLR-53 Clustered lighting + ms table | GPU profiler: bandwidth- vs ALU-bound, occupancy |
| **D** | Jun – Aug | CLR-45 Tracy, CLR-26 Threading: job system + parallel pass recording | Scaling across cores; false sharing reproduced and fixed |
| **E** | Sep – Oct | CLR-59 Frame optimization pass | The whole frame on CPU and GPU, from X to Y ms |
| **F** | Nov – Dec, stretch | CLR-55 LBVH + compute shadows, hardware ray query (CLR-28) as the reference; CLR-54 TAA | Radix sort and Morton codes on the GPU |

**Low-level reading** (added to step 1 of the milestone):

- **A:** Bakhvalov, *Performance Analysis and Tuning on Modern CPUs*; Drepper, *What Every
  Programmer Should Know About Memory*, sections 3 and 6.
- **B:** Arntzen, *Yet another blog explaining Vulkan synchronization*.
- **C:** *Real-Time Rendering* 4th ed., chapters 18 and 23; Giesen, *A trip through the Graphics
  Pipeline 2011*; Persson, *Low-Level Thinking in High-Level Shading Languages* (GDC 2013).
- **D:** Pikus, *The Art of Writing Efficient Programs*, or Williams, *C++ Concurrency in Action*.
- **E:** the Bakhvalov chapters that match the bottleneck the frame shows.

**Not in 2027:** CLR-46 Shader reflection, CLR-18–21 (full bindless, async compute, hot reload, mesh
shaders), IBL (CLR-15, CLR-23–25), CSM, SSAO, RT reflections, virtual shadow maps, scene graph, a
full material system, side-topic mini-programs. Tickets with `Milestone: As needed` are done only
when a scoped item needs them.

**How a milestone runs:**

1. Topic → reading (books in `../Graphics`, articles, docs, the milestone's low-level reading) → quiz.
2. Design page → AI review.
3. Work-style tickets from the AI (task, acceptance criteria, constraints). Core code is written by
   hand and reviewed by the AI; scaffolding may be generated. Same checklist as at work: a first
   patchset I would merge, numbers in the commit message.
4. Last ticket is a bug: the AI plants one in my code, I find it with RenderDoc and validation layers.

**Done means:** builds with one command, screenshots or GIF, README with decisions, trade-offs and
numbers, a perf write-up (the bottleneck, the tool that found it, the fix, numbers before and
after), and a line on what was written by hand vs generated.

**Planning:** once per cycle, 30 minutes on its first evening; switch the *Current milestone* view in
Obsidian to the new letter. Every other evening starts at the milestone's first open item in the
table's order; the view sorts by ticket number.

**Weekly schedule (from Jan 2, 2027):** Caldera has Thu, Fri and one weekend day; Mon to Wed belong
to another project, and the other weekend day stays free.

| Day | Work |
|---|---|
| Thu | Reading and design; the AI prepares the scaffolding |
| Fri | The ticket's core code, by hand |
| Sat or Sun | Finish, measure, write down the decisions, commit |

The weekend day is Sat by default and moves to Sun when Sat has to be free. A missed day is dropped;
it does not pile up. In a week when the other project has a release or a playtest, only Fri and the
weekend day stay. Each session ends with a "next step" line in the ticket. Review the schedule at the
end of January.
