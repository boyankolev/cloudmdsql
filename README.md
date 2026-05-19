# CloudMdsQL — Query compiler for integration queries against heterogeneous data stores

This repository contains the compiler for the **CloudMdsQL query language**, developed at [INRIA](https://www.inria.fr) as part of the CoherentPaaS project (EU FP7 #611068).

**Paper:** [CloudMdsQL: querying heterogeneous cloud data stores with a common language](https://doi.org/10.1007/s10619-015-7185-y) — *Distributed and Parallel Databases (DAPD), Springer, 2016*

**Paper:** [Parallel query processing in a polystore](https://doi.org/10.1007/s10619-021-07322-5) — *Distributed and Parallel Databases (DAPD), Springer, 2021*

---

## Overview

CloudMdsQL is a functional SQL-like query language capable of querying multiple heterogeneous cloud data stores — relational, document, graph, key-value, and HDFS — within a single unified query. It embeds native query invocations to each data store's local query interface, preserving their full expressivity while enabling cross-store joins, unions, and aggregations through a common relational data model.

This compiler is one component of the broader **CloudMdsQL distributed query engine**, which was developed collaboratively within the CoherentPaaS consortium:
- **This compiler** — defines the CloudMdsQL language, parses queries, performs rule-based rewriting, and generates JSON execution plans (this repo)
- **Query operator engine** — executes the generated plans, passing sub-plans to data store wrappers (developed by consortium partner)
- **Data store wrappers** — connectors for Derby, MonetDB, MongoDB, HBase, MDX, and a graph database (developed by consortium partners, using the wrapper API defined here)

The full system was evaluated at terabyte scale across heterogeneous data stores.

---

## Performance

With the CloudMdsQL concept ported into the LeanXcale distributed query engine, the polystore (see the 2021 DAPD paper) achieved **4× throughput improvements over Apache Spark SQL** on representative TB-scale benchmarks involving heterogeneous data sources.

The performance gain comes from **bind join push-down** — a rule-based query rewriting technique described below. Spark SQL retrieves full tables from each store and joins them in-memory. CloudMdsQL instead rewrites sub-queries to push join key sets into each data store before the join, regardless of whether the store is a SQL database, a NoSQL store, or HDFS. This structural advantage — not cost model tuning — is the source of the performance difference.

Results and evaluation methodology are detailed in the accompanying paper.

---

## Query Language

CloudMdsQL extends SQL with **named table expressions**: embedded invocations to a data store's native query interface that return tabular datasets according to a specified signature (column names and types), similarly to table-valued user-defined functions. This allows queries like:

```sql
T1(x int, y int)@derby = (SELECT x, y FROM A)
T2(x int, z array)@mongo = {*
  return db.A.find( {x: {$lt: 10}}, {x:1, z:1} );
*}
SELECT T1.x, T2.z FROM T1, T2
WHERE T1.x = T2.x AND T1.y <= 3
```

Named table expressions can embed the full native query interface of each store — SQL, MongoDB JSON queries, HBase scans, graph traversals, MDX — while the outer query performs cross-store relational operations.

---

## Key Optimization: Bind Join Push-Down

The primary optimization in CloudMdsQL is **bind join**: when joining a table from store A with a table from store B, if A is already filtered or small, the CloudMdsQL compiler rewrites the sub-query to B to include an early filter on the join keys from A.

For SQL-capable stores, this is expressed as an `IN (val1, val2, ...)` clause added to the sub-query to B:

```sql
-- Original query joining a small/filtered Derby table with a large MonetDB table:
A(id int, x int)@derby = (SELECT a.id, a.x FROM a)
B(id int, y int)@monet = (SELECT b.id, b.y FROM b)
SELECT a.x, b.y FROM b JOIN BIND a ON b.id = a.id

-- Compiler rewrites the MonetDB sub-query to push A's join keys:
-- SELECT b.id, b.y FROM b WHERE id IN (id1, id2, ...)
```

For non-SQL stores, bind join keys are passed as a collection through the wrapper API, allowing native queries to filter early regardless of the store's query language.

This rewriting is **rule-based**: the compiler applies push-down rules (bind join, filter push-down, aggregate push-down) without cost estimation. The user signals bind join intent explicitly in the query; the compiler handles the rewriting and wrapper API interaction.

---

## Data Model

A schema-less relational model is used as the common data model: datasets retrieved from any data store are presented as tables, enabling binary operations (joins, unions, etc.) across store boundaries. NoSQL data stores whose models are subsets of the relational model (key-value, document) can be queried via SQL-like sub-queries. Other stores are queried via embedded native statements that produce compliant tabular output.

---

## Compiler Architecture

```
CloudMdsQL Query
      │
      ▼
 ┌─────────────┐
 │   Parser    │  C++ / Boost.Spirit (context-free grammar)
 └─────────────┘
      │
      ▼
 ┌──────────────────┐
 │ Semantic Analyser│  Named table expression signature resolution
 │                  │  and type checking
 └──────────────────┘
      │
      ▼
 ┌───────────────────────────────┐
 │ Rule-Based Query Rewriter     │  Bind join push-down,
 │                               │  filter push-down,
 │                               │  aggregate push-down to SQL stores
 └───────────────────────────────┘
      │
      ▼
 ┌──────────────────────────────────────┐
 │ JSON Execution Plan                  │  Query execution tree with
 │                                      │  sub-plans and bind join key
 │                                      │  sets for each wrapper
 └──────────────────────────────────────┘
```

The compiler performs:
- **Parsing** of CloudMdsQL queries using Boost.Spirit for context-free grammar parsing
- **Semantic analysis** resolving named table expression signatures and type checking
- **Rule-based query rewriting** including bind join push-down, filter push-down, and aggregate push-down to SQL-capable stores; bind join key set generation for non-SQL stores
- **Plan generation** as a JSON document encoding the query execution tree, consumed by the operator engine; sub-plans and bind join key sets are passed to wrappers through the defined API

---

## Wrapper API

The compiler defines the API that data store wrappers must implement. Each wrapper receives:
- A **sub-plan** in JSON describing the local query to execute
- Optionally, a **bind join key set** — a collection of join key values from the other side of the join, to be used for early filtering in the local query

This API was used by consortium partners to implement wrappers for: Derby, MonetDB (SQL), MongoDB (native JSON and SQL-like), HBase (native), MDX, and a graph database.

---

## Installation

**Prerequisites:**
- g++ 4.7 or later (C++11 enabled) — tested up to g++ 9.4
- make
- curl or wget (for downloading Boost headers)

**One-command setup:**

The `setup.sh` script downloads the required Boost 1.53 headers automatically and builds the project:

```bash
git clone https://github.com/boyankolev/cloudmdsql
cd cloudmdsql
bash setup.sh
```

That's it. Boost headers are downloaded to `src/boost/`.

**Manual build (if you already have Boost 1.53):**

Place the Boost headers at `src/boost/` so that `src/boost/spirit/` is a valid path, then:

```bash
cd src
make
cd ..
```

**Build artefacts** (in `src/`):
- **`mdbql`** — standalone executable; reads a CloudMdsQL query from stdin (or a file argument) and writes the JSON execution plan to stdout
- **`libmdbql.a`** — static library for linking into C++ applications
- **`libmdbql.so`** — dynamic library for linking into C++ applications

**C++ API:**
Include `mdbql.hpp` and call:
```cpp
std::string plan_or_error = mdbql::compile(query_string);
```
Returns the JSON execution plan on success, or a JSON error description on failure.

---

## Testing

The `./queries` subdirectory contains example CloudMdsQL queries. Run a test with:

```bash
./src/mdbql queries/07_Oper_JOIN.mdbql
```

---

## Project Status

This is **research code** from the CoherentPaaS project, developed at INRIA Montpellier (2013–2016) and published here for reference alongside the paper. It is currently not actively maintained. The repository reflects the state of the compiler as used in the research evaluation.

---

## License

Copyright (c) 2016, INRIA, France

Distributed under the **MIT License** — see accompanying `LICENSE` file.

---

## Acknowledgements

Research funded by the European Commission under FP7 programme project #611068 (CoherentPaaS).

**Author:** Boyan Kolev — [Google Scholar](https://scholar.google.com/citations?user=4x5DMjcAAAAJ&hl=en) · [LinkedIn](https://www.linkedin.com/in/boyan-kolev-b431584)
